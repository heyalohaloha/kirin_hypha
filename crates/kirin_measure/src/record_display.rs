//! Record世代に結び付いたRecord表示スナップショット。
//!
//! 計測・TRACE・plugin_dataの正本とは独立したread-only presentation cache。
//! Measure/IO Threadが同じ`RecordStateMachine`経由で更新し、GUIは世代付きの
//! 1スナップショットだけを読む。Audio Threadからは呼ばない。

use crate::{DeltaMode, DeltaResult, DeltaSnapshot, MeasureResult, SessionSummary};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Mutex;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum RecordDisplayStatus {
    #[default]
    Empty,
    Live,
    Finalizing,
    Finalized,
    Unavailable,
    Dismissed,
}

/// What this exact writer had proved when it closed. The metering summary is independent.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(u8)]
pub enum RecordArtifact {
    #[default]
    Unknown,
    Published,
    PairPending,
    Diagnostic,
    WriteFailed,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecordDisplayPair {
    pub project_hash: String,
    pub pre_instance_id: String,
    pub binding_generation: u64,
}

#[derive(Debug, Clone, Default)]
pub struct RecordDisplaySnapshot {
    pub artifact: RecordArtifact,
    pub generation: u64,
    pub status: RecordDisplayStatus,
    pub measure: Option<MeasureResult>,
    pub summary: Option<SessionSummary>,
    pub delta: Option<DeltaResult>,
    /// このRecord世代のPOST差分を作ったPRE。表示整合性の照合だけに使う。
    pub pair: Option<RecordDisplayPair>,
    pub measure_started: bool,
}

#[derive(Debug, Default)]
pub struct RecordDisplayStore {
    inner: Mutex<RecordDisplaySnapshot>,
    wav_binding_generation: AtomicU64,
}

impl RecordDisplayStore {
    pub fn begin(&self, generation: u64) {
        if generation == 0 {
            return;
        }
        let mut state = self.lock();
        if state.generation == generation
            && matches!(
                state.status,
                RecordDisplayStatus::Live | RecordDisplayStatus::Finalizing
            )
        {
            return;
        }
        *state = RecordDisplaySnapshot {
            generation,
            status: RecordDisplayStatus::Live,
            ..RecordDisplaySnapshot::default()
        };
        self.wav_binding_generation.store(0, Ordering::Release);
    }

    pub fn mark_measure_started(&self, generation: u64) {
        let mut state = self.lock();
        if state.generation != generation {
            return;
        }
        if state.status == RecordDisplayStatus::Live {
            state.measure_started = true;
        } else if state.status == RecordDisplayStatus::Finalized
            && !state.measure_started
            && state.measure.is_none()
            && state.summary.is_none()
        {
            // Measure ThreadがRecordを観測した直後にStopと競合した場合、Stop側はまだ
            // `measure_started`を見られず空結果へ閉じることがある。その同じ世代を実際に
            // 引き受けたMeasure ThreadだけがFinalizingへ戻し、次loopのtight-drainで閉じる。
            state.measure_started = true;
            state.status = RecordDisplayStatus::Finalizing;
        }
    }

    /// Stop要求を表示状態へ反映する。
    ///
    /// Measure ThreadがRecord入口をまだ観測していなければ、集計対象は0 sampleなので
    /// 空の確定結果へ直ちに閉じる。観測済みならtight-drain完了までFinalizingを維持する。
    pub fn request_stop(&self, generation: u64) {
        let mut state = self.lock();
        if state.generation != generation || state.status != RecordDisplayStatus::Live {
            return;
        }
        state.status = if state.measure_started {
            RecordDisplayStatus::Finalizing
        } else {
            RecordDisplayStatus::Finalized
        };
    }

    pub fn publish_measure(
        &self,
        generation: u64,
        measure: MeasureResult,
        summary: SessionSummary,
    ) {
        let mut state = self.lock();
        if state.generation != generation
            || !matches!(
                state.status,
                RecordDisplayStatus::Live | RecordDisplayStatus::Finalizing
            )
        {
            return;
        }
        state.measure = Some(measure);
        state.summary = Some(summary);
    }

    pub fn publish_delta(
        &self,
        generation: u64,
        delta: DeltaResult,
        pair: Option<RecordDisplayPair>,
    ) {
        let mut state = self.lock();
        if state.generation != generation
            || !state.measure_started
            || !matches!(
                state.status,
                RecordDisplayStatus::Live | RecordDisplayStatus::Finalizing
            )
        {
            return;
        }
        if state.pair.is_some() && state.pair != pair {
            // A later observation cannot replace data under the frozen Record label.
            return;
        }
        if state.pair.is_none() {
            state.pair = pair;
        }
        state.delta = Some(materialize_last_active(delta));
    }

    pub fn finalize(&self, generation: u64, summary: Option<SessionSummary>) {
        let mut state = self.lock();
        if state.generation != generation
            || !matches!(
                state.status,
                RecordDisplayStatus::Live | RecordDisplayStatus::Finalizing
            )
        {
            return;
        }
        state.summary = summary;
        state.status = RecordDisplayStatus::Finalized;
    }

    pub(crate) fn set_artifact_at_close(&self, generation: u64, value: RecordArtifact) {
        let mut state = self.lock();
        if generation != 0
            && state.generation == generation
            && !matches!(
                state.status,
                RecordDisplayStatus::Empty | RecordDisplayStatus::Dismissed
            )
        {
            state.artifact = value;
        }
    }

    pub fn mark_unavailable(&self, generation: u64) {
        let mut state = self.lock();
        if state.generation != generation
            || !matches!(
                state.status,
                RecordDisplayStatus::Live | RecordDisplayStatus::Finalizing
            )
        {
            return;
        }
        // Live I must never be presented as a final result after a failed drain.
        state.summary = None;
        state.status = RecordDisplayStatus::Unavailable;
    }

    /// A Record aborted before it was committed has no result: its display ends without one, and
    /// a late drain of the same generation can no longer finalize a short Record there.
    pub fn abandon(&self, generation: u64) {
        let mut state = self.lock();
        if state.generation == generation {
            self.wav_binding_generation.store(0, Ordering::Release);
            *state = RecordDisplaySnapshot {
                generation,
                status: RecordDisplayStatus::Dismissed,
                ..RecordDisplaySnapshot::default()
            };
        }
    }

    /// 最終確定後に最初の実測Watch結果が届いた時だけ表示をWatchへ戻す。
    pub fn dismiss_on_watch_result(&self) {
        let mut state = self.lock();
        if matches!(
            state.status,
            RecordDisplayStatus::Finalized | RecordDisplayStatus::Unavailable
        ) {
            state.status = RecordDisplayStatus::Dismissed;
        }
    }

    #[cfg(test)]
    pub fn snapshot(&self) -> RecordDisplaySnapshot {
        self.lock().clone()
    }

    pub fn try_snapshot(&self) -> Option<RecordDisplaySnapshot> {
        self.inner.try_lock().ok().map(|state| state.clone())
    }

    pub fn set_wav_binding_pending(&self, generation: u64, pending: bool) {
        let state = self.lock();
        if state.generation == generation && wav_binding_status_allowed(generation, state.status) {
            self.wav_binding_generation.store(
                if pending {
                    generation.checked_add(1).unwrap_or(0)
                } else {
                    0
                },
                Ordering::Release,
            );
        }
    }

    pub fn try_wav_binding_pending(&self, generation: u64) -> Option<bool> {
        self.inner.try_lock().ok().map(|state| {
            state.generation == generation
                && wav_binding_status_allowed(generation, state.status)
                && generation.checked_add(1).is_some_and(|encoded| {
                    self.wav_binding_generation.load(Ordering::Acquire) == encoded
                })
        })
    }

    fn lock(&self) -> std::sync::MutexGuard<'_, RecordDisplaySnapshot> {
        match self.inner.lock() {
            Ok(guard) => guard,
            Err(poisoned) => poisoned.into_inner(),
        }
    }
}

fn wav_binding_status_allowed(generation: u64, status: RecordDisplayStatus) -> bool {
    (generation == 0 && status == RecordDisplayStatus::Empty)
        || (generation != 0
            && matches!(
                status,
                RecordDisplayStatus::Finalized | RecordDisplayStatus::Dismissed
            ))
}

fn materialize_last_active(delta: DeltaResult) -> DeltaResult {
    if delta.mode != DeltaMode::Stale {
        return delta;
    }
    let Some(snapshot) = delta.last_active.clone() else {
        return delta;
    };
    delta_from_snapshot(snapshot, delta.mode, delta.comparison)
}

fn delta_from_snapshot(
    snapshot: DeltaSnapshot,
    mode: DeltaMode,
    comparison: crate::ComparisonSnapshot,
) -> DeltaResult {
    DeltaResult {
        lufs: snapshot.lufs,
        lufs_s: snapshot.lufs_s,
        psr: snapshot.psr,
        tp: snapshot.tp,
        n_prime_total: snapshot.n_prime_total,
        crest: snapshot.crest,
        sharpness: snapshot.sharpness,
        psb_bark: snapshot.psb_bark,
        mode,
        last_active: Some(snapshot),
        comparison,
    }
}

#[cfg(test)]
#[path = "record_display_tests.rs"]
mod tests;

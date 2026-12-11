//! Always-on mastering meter session.
//!
//! This state is independent from Record/Keep, Watch playback passes, pairing, and Guide. Only
//! active audio advances it; inactive/bypassed time is a pause, and only an explicit reset clears
//! accumulated statistics. The owner lives outside the replaceable Measure worker so a worker
//! restart does not implicitly discard the session.

use crate::channel_layout::ChannelLayout;
use crate::engine::ContentWindowObservation;
use crate::meter_clock::MeterClockTracker;
use crate::meter_history::MeterHistory;
use crate::meter_history::METER_HISTORY_CHANNELS;
use crate::{
    MeasureEngine, MeasureResult, MeterClockStart, MeterHistoryAux, MeterHistoryEntry,
    MeterHistoryResolution, SessionSummary, StereoMeter, StereoMeterSnapshot,
};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;
#[path = "meter_session_coverage.rs"]
mod coverage;
pub use coverage::{MeterSessionSnapshotV2, MeterSessionSummaryStatus};
#[path = "time_observation.rs"]
pub mod time_observation;
use crate::watch_playback_pass::w5::meter_window::{W5MeasuredPoint, W5MeterTail, W5WindowTracker};
use time_observation::TimeObservations;
pub use time_observation::{TimeAuxiliaryClock, TimeRawPoint, TimeSourceSpan, TimeWirePoint};
#[path = "time_session_access.rs"]
mod time_access;

/// 次の測定区間 id を取る。プロセス内で単調増加し、0 は決して返さない。
///
/// 区間は「同じ map・同じ rate で測り続けた範囲」であり、時刻でも通し番号でもない。engine を
/// 別の layout / sample rate で作り直したときに新しい値を取る。2 つの値を比較する意味があるのは
/// 「同じか違うか」だけで、差や大小に意味は無い。
pub fn next_measurement_epoch() -> u64 {
    static NEXT: AtomicU64 = AtomicU64::new(1);
    NEXT.fetch_add(1, Ordering::Relaxed)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MeterSessionState {
    Empty,
    Active,
    Paused,
}

#[derive(Debug, Clone)]
pub struct MeterSessionSnapshot {
    pub generation: u64,
    pub state: MeterSessionState,
    pub sample_rate: u32,
    pub active_frames: u64,
    /// Session-relative endpoint of `current` (100 ms engine cadence).
    pub observed_frames: u64,
    pub run_max_lufs_s: Option<(u64, f64)>,
    pub continuous_observed_frames: u64,
    /// Latest complete 100 ms observation. Session summary includes later processed 10 ms audio.
    pub current: MeasureResult,
    /// S/Crest and the engine's 10 ms M maximum are published at 100 ms; TP covers processed audio.
    pub maximum: MeasureResult,
    /// EBU Mode Maximum Momentary through the same complete 100 ms observation boundary.
    pub max_lufs_m: Option<f64>,
    pub summary: SessionSummary,
    pub plr: Option<f64>,
    /// The song's PSR since the reset: the highest 400 ms sample peak minus the highest
    /// short-term loudness. One figure for the whole song, read where it is loudest.
    pub song_psr: Option<f64>,
    pub stereo: StereoMeterSnapshot,
    /// The layout this session's engine was built for. The slot order is the buffer order, so a
    /// reader names a channel by its role rather than by where it happened to sit.
    pub layout: ChannelLayout,
    /// Which measurement span these values belong to. Values from two spans are not the same
    /// measurement and must not be shown or aggregated together (D-12).
    pub measurement_epoch: u64,
}

#[path = "meter_session_publication.rs"]
mod publication;
pub use publication::{MeterSessionPublication, METER_STALL_AFTER};
pub(crate) use publication::{WatchObservation, WatchRead, WatchSurround51};

pub struct MeterSession {
    engine: MeasureEngine,
    sample_rate: u32,
    n_channels: usize,
    generation: u64,
    active_frames: u64,
    processed_origin_frames: u64,
    state: MeterSessionState,
    current: MeasureResult,
    maximum: MeasureResult,
    max_lufs_m: Option<f64>,
    run_max_lufs_s: Option<(u64, f64)>,
    /// Highest sample peak since the reset (dBFS), the peak PSR reads, from every observation.
    max_psr_peak: Option<f64>,
    summary: SessionSummary,
    observed_frames: u64,
    stereo: StereoMeter,
    clock: MeterClockTracker,
    content_windows: std::collections::VecDeque<ContentWindowObservation>,
    content_revision: u64,
    history: MeterHistory,
    history_incarnation: u64,
    history_revision: u64,
    layout: ChannelLayout,
    measurement_epoch: u64,
    time: TimeObservations,
    w5: Option<W5WindowTracker>,
    w5_tail: W5MeterTail,
}

impl MeterSession {
    pub fn new(sample_rate: u32, layout: ChannelLayout) -> Result<Self, String> {
        Self::new_in_epoch(sample_rate, layout, 0)
    }

    /// `epoch` は測定区間の識別子。engine が別の layout / sample rate で作り直されるたびに
    /// 呼び出し側が進める。0 は「区間が割り当てられていない」で、比較の対象にしない。
    pub fn new_in_epoch(
        sample_rate: u32,
        layout: ChannelLayout,
        measurement_epoch: u64,
    ) -> Result<Self, String> {
        let n_channels = layout.channel_count();
        if n_channels > METER_HISTORY_CHANNELS {
            return Err(format!(
                "Meter Session supports at most {METER_HISTORY_CHANNELS} channels"
            ));
        }
        let mut engine = MeasureEngine::new(sample_rate, layout)?;
        engine.enable_session_summary_cache()?;
        engine.enable_content_grid(sample_rate);
        let processed_origin_frames = engine.session_processed_frames();
        let stereo = StereoMeter::new(sample_rate, layout)?;
        static NEXT_HISTORY_INCARNATION: AtomicU64 = AtomicU64::new(1);
        Ok(Self {
            engine,
            sample_rate,
            n_channels,
            generation: 1,
            active_frames: 0,
            processed_origin_frames,
            state: MeterSessionState::Empty,
            current: MeasureResult::default(),
            maximum: MeasureResult::default(),
            max_lufs_m: None,
            run_max_lufs_s: None,
            max_psr_peak: None,
            summary: SessionSummary::default(),
            observed_frames: 0,
            stereo,
            clock: MeterClockTracker::new(),
            content_windows: std::collections::VecDeque::with_capacity(64),
            content_revision: 0,
            history: MeterHistory::new(),
            history_incarnation: NEXT_HISTORY_INCARNATION.fetch_add(1, Ordering::Relaxed),
            history_revision: 0,
            layout,
            measurement_epoch,
            time: TimeObservations::new(),
            w5: (n_channels <= 2).then(|| W5WindowTracker::new(sample_rate, n_channels as u32)),
            w5_tail: W5MeterTail::default(),
        })
    }

    /// Adds one direct, active input span. Replayed Record pre-roll must never call this method.
    /// Invalid spans fail closed without advancing either time or EBU state.
    pub fn push_active(&mut self, interleaved: &[f64]) -> bool {
        self.push_active_at(interleaved, MeterClockStart::unknown())
    }

    /// Adds one direct, active input span with its optional DAW presentation-clock start.
    pub fn push_active_at(&mut self, interleaved: &[f64], clock: MeterClockStart) -> bool {
        self.push_active_at_with_w5(interleaved, clock, |w5, frames| {
            w5.accept_active(frames, None)
        })
    }

    pub(crate) fn push_active_at_with_w5(
        &mut self,
        interleaved: &[f64],
        clock: MeterClockStart,
        evidence: impl FnOnce(&mut W5WindowTracker, u64),
    ) -> bool {
        if interleaved.is_empty()
            || !interleaved.len().is_multiple_of(self.n_channels)
            || interleaved.iter().any(|sample| !sample.is_finite())
        {
            self.retire_w5();
            return false;
        }
        let frames = (interleaved.len() / self.n_channels) as u64;
        if let Some(w5) = self.w5.as_mut() {
            evidence(w5, frames);
        }
        self.active_frames = self.active_frames.saturating_add(frames);
        self.state = MeterSessionState::Active;
        self.clock.push_span(frames, clock);
        self.time.retire_other_run(self.clock.current_input_run());
        self.time.note_clock(clock);
        self.history
            .set_step_frames(((u64::from(self.sample_rate) + 5) / 10).max(1));
        let span = self.time_source_span();
        self.engine.push_observed_with_session_facts_at(
            interleaved,
            clock,
            |_, current, observed_samples, max_lufs_m, summary| {
                self.summary = summary.unwrap_or_default();
                const MAX_HISTORY_CLIP_EVENTS: u64 = u32::MAX as u64;
                let previous_clip_events = self.stereo.session_clip_events();
                let stereo_advanced = self.stereo.push_observation(observed_samples);
                let stereo_snapshot = stereo_advanced.then(|| self.stereo.snapshot());
                let session_clip_events = self.stereo.session_clip_events();
                let clip_event_count = stereo_advanced.then_some(session_clip_events).map_or(
                    [0; METER_HISTORY_CHANNELS],
                    |events| {
                        std::array::from_fn(|channel| {
                            events[channel]
                                .saturating_sub(previous_clip_events[channel])
                                .min(MAX_HISTORY_CLIP_EVENTS) as u32
                        })
                    },
                );
                self.current = current.clone();
                self.max_lufs_m = max_lufs_m;
                self.maximum.lufs_m = max_lufs_m;
                self.maximum.true_peak = current.tp_session_max;
                for (maximum, value) in [
                    (&mut self.maximum.lufs_s, current.lufs_s),
                    (&mut self.maximum.crest, current.crest),
                ] {
                    if let Some(value) = value.filter(|v| v.is_finite()) {
                        *maximum = Some(maximum.map_or(value, |old| old.max(value)));
                    }
                }
                // The same sample peak PSR reads (engine_readout.rs), taken from the observation
                // itself: a peak in a passage too quiet for loudness still counts.
                let peak = observed_samples
                    .iter()
                    .map(|s| s.abs())
                    .fold(0.0_f64, f64::max);
                if peak > 0.0 && peak.is_finite() {
                    let peak_db = 20.0 * peak.log10();
                    self.max_psr_peak =
                        Some(self.max_psr_peak.map_or(peak_db, |old| old.max(peak_db)));
                }
                self.observed_frames = self
                    .observed_frames
                    .saturating_add((observed_samples.len() / self.n_channels) as u64);
                let mut clock = self
                    .clock
                    .consume_observation((observed_samples.len() / self.n_channels) as u64);
                // Preserve the unrounded Meter-consumed endpoint for an adjacent-frame
                // witness. Partial observations still never qualify as published windows.
                let w5_observed_endpoint = if clock.usable_for_history
                    && clock.timeline_source == crate::CaptureClockSource::ProjectTimeline
                {
                    clock.timeline_endpoint_samples
                } else {
                    None
                };
                // A startup or provenance edge may close a partial cell. Process its PCM and
                // account for it, but never publish it as a complete 100 ms history fact.
                clock.usable_for_history &= observed_samples.len() / self.n_channels
                    == (self.sample_rate as usize + 5) / 10;
                Self::observe_run_max_s(
                    &mut self.run_max_lufs_s,
                    self.sample_rate,
                    clock,
                    current.lufs_s,
                );
                if clock.usable_for_history {
                    let correlation = stereo_snapshot.and_then(|snapshot| snapshot.correlation);
                    self.history.push(
                        self.measurement_epoch,
                        self.generation,
                        clock.run_id,
                        self.observed_frames,
                        (clock.timeline_endpoint_samples, clock.timeline_source),
                        current,
                        MeterHistoryAux {
                            correlation,
                            clip_event_count,
                        },
                    );
                    self.history_revision = self.history_revision.wrapping_add(1);
                }
                let wire = TimeWirePoint {
                    span,
                    run: clock.run_id,
                    observed: self.observed_frames,
                    endpoint: clock.timeline_endpoint_samples,
                    clock: clock.timeline_source as u8,
                    usable: clock.usable_for_history,
                    auxiliary: clock.auxiliary_endpoint_samples.and_then(|endpoint| {
                        TimeAuxiliaryClock::new(clock.auxiliary_source, endpoint)
                    }),
                    continuous_frames: clock.continuous_frames,
                    latency_known: clock.presentation_latency.source
                        != crate::PresentationLatencySource::Unknown
                        && clock.presentation_latency.input.is_some()
                        && clock.presentation_latency.output.is_some(),
                    clock_origin: self.time.clock_origin(),
                    playback_start: clock.playback_start,
                    crest: current.crest,
                    timing: time_observation::pair_timing(observed_samples, self.n_channels),
                    values: [
                        current.lufs_m,
                        current.lufs_s,
                        current.true_peak,
                        current.psr,
                        self.summary
                            .max_true_peak
                            .zip(self.summary.lufs_i)
                            .map(|(p, i)| p - i),
                        stereo_snapshot.and_then(|point| point.correlation),
                    ],
                };
                let completed = std::time::Instant::now();
                self.time.push(wire, completed);
                let w5_point = self.w5.as_mut().and_then(|tracker| {
                    let windows = tracker.close_observed(observed_samples, w5_observed_endpoint);
                    (wire.usable && (windows.short_400ms.is_some() || windows.long_3s.is_some()))
                        .then_some((TimeRawPoint { wire, completed }, windows))
                });
                self.w5_tail.observed(w5_point);
            },
            |point| {
                if self.content_windows.len() == 64 {
                    self.content_windows.pop_front();
                }
                self.content_windows.push_back(point);
                self.content_revision = self.content_revision.wrapping_add(1);
            },
        );
        // Session summary covers every EBU-processed sample, including a Stop tail below
        // the next 100 ms TIME publication. Do not mutate any completed TIME point with this tail.
        self.summary = self.engine.cached_session_summary();
        self.maximum.true_peak = self.summary.max_true_peak;
        true
    }

    /// Changes only with history facts or explicit reset, never merely with a UI poll or pause.
    /// The incarnation also distinguishes replacement sessions with equal frame/generation counts.
    pub(crate) fn history_publication_revision(&self) -> (u64, u64, u64) {
        (
            self.history_incarnation,
            self.generation,
            self.history_revision.wrapping_add(self.content_revision),
        )
    }

    pub(crate) fn recent_content_windows(
        &self,
        max_entries: usize,
    ) -> Vec<ContentWindowObservation> {
        self.content_windows
            .iter()
            .copied()
            .skip(self.content_windows.len().saturating_sub(max_entries))
            .collect()
    }

    pub fn recent_history(
        &self,
        resolution: MeterHistoryResolution,
        max_entries: usize,
    ) -> Vec<MeterHistoryEntry> {
        self.history.recent(resolution, max_entries)
    }

    pub fn recent_history_decimated(
        &self,
        resolution: MeterHistoryResolution,
        max_entries: usize,
        max_output: usize,
    ) -> Vec<MeterHistoryEntry> {
        self.history
            .recent_decimated(resolution, max_entries, max_output)
    }

    pub(crate) fn latest_w5_measurement(&self) -> Option<&W5MeasuredPoint> {
        self.w5_tail.latest()
    }

    pub(crate) fn w5_pre_measurements(
        &self,
    ) -> Vec<crate::meter_delta_history::w5_level_reader::W5LevelPoint> {
        self.w5_tail
            .iter()
            .filter_map(|(raw, windows)| {
                crate::meter_delta_history::w5_level_reader::W5LevelPoint::from_pre(
                    raw.wire, *windows,
                )
            })
            .collect()
    }

    pub(crate) fn retire_w5(&mut self) {
        self.w5_tail.clear();
        if let Some(w5) = self.w5.as_mut() {
            w5.retire();
        }
    }

    pub fn pause(&mut self) {
        if self.state == MeterSessionState::Active {
            self.retire_w5();
            self.time.retire_current();
            self.clock.break_continuity();
            self.engine.break_content_continuity();
        }
        if self.state != MeterSessionState::Empty {
            self.state = MeterSessionState::Paused;
        }
    }

    pub fn reset(&mut self) {
        self.w5_tail.clear();
        if let Some(w5) = self.w5.as_mut() {
            w5.reset();
        }
        self.time.reset();
        self.engine.reset();
        self.processed_origin_frames = self.engine.session_processed_frames();
        self.generation = self.generation.wrapping_add(1).max(1);
        self.active_frames = 0;
        self.state = MeterSessionState::Empty;
        self.current = MeasureResult::default();
        self.maximum = MeasureResult::default();
        self.max_lufs_m = None;
        self.run_max_lufs_s = None;
        self.max_psr_peak = None;
        self.summary = SessionSummary::default();
        self.observed_frames = 0;
        self.stereo.reset();
        self.clock.reset();
        self.content_windows.clear();
        self.content_revision = self.content_revision.wrapping_add(1);
        self.history.reset();
        self.history_revision = self.history_revision.wrapping_add(1);
    }

    /// Clears the user-resettable Hybrid VU TP maximum and Clip latch without changing the
    /// Meter Session, its history, or Record/Keep-independent cumulative facts.
    pub fn clear_peak_clip_holds(&mut self) {
        self.stereo.clear_peak_clip_holds();
    }

    /// この session が実際に測っている配置。比較の相手が同じ map で測ったかを確かめる側が読む
    /// （`MeterDeltaHistoryExchange`）。チャンネル数から推測させないための accessor である。
    pub fn layout(&self) -> ChannelLayout {
        self.layout
    }

    pub fn snapshot(&self) -> MeterSessionSnapshot {
        MeterSessionSnapshot {
            generation: self.generation,
            state: self.state,
            sample_rate: self.sample_rate,
            active_frames: self.active_frames,
            observed_frames: self.observed_frames,
            run_max_lufs_s: self.run_max_lufs_s,
            continuous_observed_frames: self.current_contiguous_observed_frames(),
            current: self.current.clone(),
            maximum: self.maximum.clone(),
            max_lufs_m: self.max_lufs_m,
            summary: self.summary,
            plr: self
                .summary
                .max_true_peak
                .zip(self.summary.lufs_i)
                .map(|(peak, integrated)| peak - integrated)
                .filter(|value| value.is_finite()),
            song_psr: self
                .max_psr_peak
                .zip(self.maximum.lufs_s)
                .map(|(peak, short_term)| peak - short_term)
                .filter(|value| value.is_finite()),
            stereo: self.stereo.snapshot(),
            layout: self.layout,
            measurement_epoch: self.measurement_epoch,
        }
    }
}

#[cfg(test)]
#[path = "meter_session_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "meter_session_maximum_tests.rs"]
mod maximum_tests;

#[cfg(test)]
#[path = "meter_session_summary_tests.rs"]
mod summary_tests;

#[cfg(test)]
#[path = "time_observation_tests.rs"]
mod time_tests;

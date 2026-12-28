//! Always-on mastering meter session.
//!
//! This state is independent from Record/Record, Watch playback passes, pairing, and Guide. Only
//! active audio advances it; inactive/bypassed time is a pause, and only an explicit reset clears
//! accumulated statistics. The owner lives outside the replaceable Measure worker so a worker
//! restart does not implicitly discard the session.

use crate::channel_layout::ChannelLayout;
use crate::engine::ContentWindowObservation;
use crate::meter_clock::MeterClockTracker;
use crate::meter_history::{MeterHistory, METER_HISTORY_CHANNELS};
use crate::{
    MeasureEngine, MeasureResult, MeterClockStart, MeterHistoryAux, MeterHistoryEntry,
    MeterHistoryResolution, SessionSummary, StereoMeter, StereoMeterSnapshot,
};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;
#[path = "meter_session_clip_carry.rs"]
mod clip_carry;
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
    /// Live endpoint of `current` at 100 ms cadence; paused exact EBU endpoint
    /// when settlement succeeded. This never adds an observation to TIME.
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
    /// The song's PSR at its loudest qualified 3 s S window since reset.
    pub song_psr: Option<f64>,
    pub stereo: StereoMeterSnapshot,
    /// The layout this session's engine was built for. The slot order is the buffer order, so a
    /// reader names a channel by its role rather than by where it happened to sit.
    pub layout: ChannelLayout,
    /// Which measurement span these values belong to. Values from two spans are not the same
    /// measurement and must not be shown or aggregated together (D-12).
    pub measurement_epoch: u64,
    /// 停止中だけ値がある、まだ点になっていない端の回数と True Peak（表示用）。
    pub stop_tail: StopTail,
}

#[path = "meter_session_publication.rs"]
mod publication;
pub(crate) use publication::space_tap;
#[cfg(test)]
pub(crate) use publication::WatchSurround51;
pub use publication::{MeterSessionPublication, METER_STALL_AFTER};
pub(crate) use publication::{WatchLevelFacts, WatchMixRead, WatchObservation, WatchRead};

pub struct MeterSession {
    engine: MeasureEngine,
    sample_rate: u32,
    n_channels: usize,
    generation: u64,
    active_frames: u64,
    next_capture_frame: Option<u64>,
    processed_origin_frames: u64,
    state: MeterSessionState,
    current: MeasureResult,
    maximum: MeasureResult,
    max_lufs_m: Option<f64>,
    run_max_lufs_s: Option<(u64, f64)>,
    /// Loudest qualified 3 s S and its same-window PSR since reset.
    song_psr_at_max_s: Option<(f64, f64)>,
    summary: SessionSummary,
    stopped_max_tp: Option<f64>,
    extras: stop_tail::Extras,
    /// The exact paused EBU endpoint, separately witnessed from the TIME clock.
    stopped_ebu_cutoff: Option<u64>,
    observed_frames: u64,
    unpublished_gap_frames: u64,
    stereo: StereoMeter,
    clock: MeterClockTracker,
    content_windows: std::collections::VecDeque<ContentWindowObservation>,
    content_revision: u64,
    history: MeterHistory,
    history_incarnation: u64,
    history_revision: u64,
    held_clips: clip_carry::HeldClips,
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
            next_capture_frame: None,
            processed_origin_frames,
            state: MeterSessionState::Empty,
            current: MeasureResult::default(),
            maximum: MeasureResult::default(),
            max_lufs_m: None,
            run_max_lufs_s: None,
            song_psr_at_max_s: None,
            summary: SessionSummary::default(),
            stopped_max_tp: None,
            extras: Default::default(),
            stopped_ebu_cutoff: None,
            observed_frames: 0,
            unpublished_gap_frames: 0,
            stereo,
            clock: MeterClockTracker::new(),
            content_windows: std::collections::VecDeque::with_capacity(64),
            content_revision: 0,
            history: MeterHistory::new(),
            history_incarnation: NEXT_HISTORY_INCARNATION.fetch_add(1, Ordering::Relaxed),
            history_revision: 0,
            held_clips: Default::default(),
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
        if interleaved.is_empty() {
            self.retire_w5();
            return false;
        }
        if interleaved.iter().any(|sample| !sample.is_finite()) {
            self.cut_nonfinite_span();
            return false;
        }
        if !interleaved.len().is_multiple_of(self.n_channels) {
            self.cut_measurement_gap();
            return false;
        }
        if self.clock.next_input_discontinuous(clock) {
            self.cut_position_evidence();
        }
        let frames = (interleaved.len() / self.n_channels) as u64;
        if let Some(w5) = self.w5.as_mut() {
            evidence(w5, frames);
        }
        self.active_frames = self.active_frames.saturating_add(frames);
        self.state = MeterSessionState::Active;
        self.stopped_max_tp = None;
        self.stopped_ebu_cutoff = None;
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
                // Same-window PSR at the loudest qualified S, never independent maxima.
                snapshot_impl::update_song_psr(
                    &mut self.song_psr_at_max_s,
                    current.lufs_s,
                    current.psr,
                );
                self.observed_frames = self
                    .observed_frames
                    .saturating_add(std::mem::take(&mut self.unpublished_gap_frames))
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
                let newest = self.clock.current_input_run();
                let held = &mut self.held_clips;
                let clip_event_count =
                    self.extras
                        .settle(held, stereo_advanced, newest, &clock, clip_event_count);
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
                    pass: self.time.note_passage(self.observed_frames, &clock),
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
            let processed = self
                .engine
                .session_processed_frames()
                .saturating_sub(self.processed_origin_frames);
            if let Some(pending) = self.active_frames.checked_sub(processed) {
                // A TP cutoff query does not pad/mutate the continuous EBU filter.
                let cutoff_peak = self.engine.stopped_max_tp(pending);
                if self.engine.settle_session_pause(pending) {
                    self.stopped_ebu_cutoff = Some(self.active_frames);
                    self.stopped_max_tp = cutoff_peak;
                }
            }
            self.summary = self.engine.cached_session_summary();
            self.maximum.true_peak = self.summary.max_true_peak;
            self.retire_w5();
            self.time.retire_current();
            self.keep_stop_tail(); // 停止の直前の再生の番号を読むので、切る前に。
            self.clock.break_continuity();
            self.engine.break_content_continuity();
        }
        if self.state != MeterSessionState::Empty {
            self.state = MeterSessionState::Paused;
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

#[path = "meter_session_stop_tail.rs"]
mod stop_tail;
pub use stop_tail::{RunExtra, RunExtras, StopTail, METER_RUN_EXTRA_CAPACITY};

#[path = "meter_session_accessors.rs"]
mod accessors;

#[path = "meter_session_snapshot.rs"]
mod snapshot_impl;

#[path = "meter_session_gap.rs"]
mod gap_impl;

#[cfg(test)]
#[path = "meter_session_clip_tests.rs"]
mod clip_tests;

#[cfg(test)]
#[path = "meter_session_n1886_counted_tests.rs"]
mod n1886_counted_tests;

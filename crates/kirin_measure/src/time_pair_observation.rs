//! Exact raw joins; original POST completion time is the only comparison TTL origin.
use super::*;
use crate::meter_session::time_observation::{
    TimeRawPoint, TimeSourceSpan, TimeWirePoint, TIME_VALUE_COUNT,
};
use crate::pass_facts::{CommonWindow, PassFacts};
#[path = "time_pair_auxiliary.rs"]
mod auxiliary;
#[path = "time_pair_seek.rs"]
mod seek;
#[path = "time_pair_sound.rs"]
mod sound;
pub use sound::SoundPairPoint;

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub(super) struct TimePublication {
    pub(super) span: TimeSourceSpan,
    pub(super) points: Vec<TimeWirePoint>,
}

impl TimePublication {
    /// `None`: 片側に今の点が無い（止まった直後・始まる前）。時計が合わない証ではない。
    pub(super) fn clock_proven(&self, post: &[TimeRawPoint]) -> Option<bool> {
        self.points
            .last()
            .zip(post.last())
            .map(|(pre, post)| pre.comparison_clock_proven(post.wire))
    }

    pub(super) fn valid(&self) -> bool {
        self.span.valid()
            && self.points.len() <= METER_HISTORY_EXCHANGE_POINTS
            && self.points.iter().all(|p| p.valid(self.span))
            && self
                .points
                .windows(2)
                .all(|p| p[0].observed < p[1].observed)
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(u8)]
pub enum TimeComparisonReason {
    #[default]
    Waiting = 1,
    Active = 2,
    Stopped = 3,
    Incompatible = 4,
    Missing = 5,
    ClockUnverified = 6, // same clock kind, origin not proved yet (next transport start)
}

#[derive(Clone, Debug)]
pub struct TimeComparisonView {
    pub binding_revision: u64,
    pub pre_instance_id: String,
    pub project_hash: String,
    pub owner_id: String,
    pub post_instance_id: String,
    pub claimed_at_bits: u64,
    pub pre_span: TimeSourceSpan,
    pub post_span: TimeSourceSpan,
    pub pre_run: u64,
    pub post_run: u64,
    pub cutoff: u64,
    pub point: Option<TimeRawPoint>,
    /// Original PRE at this proved join, not reconstructed from rounded values.
    pub paired_pre: Option<TimeWirePoint>,
    pub reason: TimeComparisonReason,
    /// Internal REFERENCE UI fact; does not change the existing TIME reason or wire shape.
    pub reference_window_pending: bool,
    pub history: Vec<MeterHistoryEntry>,
}

struct PreProgress {
    span: TimeSourceSpan,
    run: u64,
    observed: u64,
    post_token: u64,
}

#[derive(Default)]
pub(super) struct TimeComparisonState {
    pub(super) join_diagnostic: JoinStage,
    pub(super) origin_facts: time_join_diagnostic::OriginFacts,
    sound: sound::SoundPairHistory,
    pre_span: Option<TimeSourceSpan>,
    post_span: Option<TimeSourceSpan>,
    pre_run: u64,
    post_run: u64,
    point: Option<TimeRawPoint>,
    paired_pre: Option<TimeWirePoint>,
    reason: TimeComparisonReason,
    reference_window_pending: bool,
    last_joined: u64,
    last_cutoff: u64,
    last_consumed_pre: u64,
    pre_admission_floor: u64,
    post_admission_floor: u64,
    joined_run: u64,
    seeks: seek::SeekAdmission,
    passes: seek::PassAlignment,
    auxiliary: auxiliary::Alignment,
    common: CommonWindow,
    /// The latest PRE publication's meter progress, for the UI's wait qualification only.
    pre_progress: Option<PreProgress>,
}

impl TimeComparisonState {
    pub(super) fn pre_progress(&self, post_token: u64) -> Option<(TimeSourceSpan, u64, u64)> {
        let progress = self.pre_progress.as_ref()?;
        (progress.post_token == post_token).then_some((
            progress.span,
            progress.run,
            progress.observed,
        ))
    }

    pub(super) fn fail(&mut self, reason: TimeComparisonReason) {
        self.sound.clear();
        self.point = None;
        self.paired_pre = None;
        self.reason = reason;
        self.reference_window_pending = false;
        if matches!(
            reason,
            TimeComparisonReason::Stopped | TimeComparisonReason::Incompatible
        ) {
            self.seeks.clear_pending();
            self.auxiliary.clear_pair_progress();
            // Both sides start their next playback from a common origin.
            self.passes.reset();
        }
    }

    pub(super) fn fail_without_pre(&mut self, reason: TimeComparisonReason) {
        self.pre_progress = None;
        self.fail(reason);
    }

    pub(super) fn ingest(
        &mut self,
        publication: Option<&TimePublication>,
        post: &[TimeRawPoint],
        history: &mut MeterHistory,
    ) {
        let Some(pre) = publication.filter(|p| p.valid()) else {
            self.join_diagnostic = JoinStage::PublicationInvalid;
            self.fail_without_pre(TimeComparisonReason::Incompatible);
            return;
        };
        let Some(latest) = post.last() else {
            self.join_diagnostic = JoinStage::PostNotStarted;
            self.fail_without_pre(TimeComparisonReason::Waiting);
            return;
        };
        let Some(pre_latest) = pre.points.last() else {
            self.join_diagnostic = JoinStage::PreNotStarted;
            self.fail_without_pre(TimeComparisonReason::Waiting);
            return;
        };
        let pre_progress = Some(PreProgress {
            span: pre_latest.span,
            run: pre_latest.run,
            observed: pre_latest.observed,
            post_token: latest.wire.span.token,
        });
        if post.iter().any(|p| !p.wire.valid(latest.wire.span))
            || !latest.wire.span.valid()
            || latest.wire.span.sample_rate != pre.span.sample_rate
            || latest.wire.span.channels != pre.span.channels
        {
            self.join_diagnostic = JoinStage::RateLayoutMismatch;
            self.fail_without_pre(TimeComparisonReason::Incompatible);
            history.reset();
            return;
        }
        if !(pre.clock_proven(post) == Some(true)
            || (self.pre_span == Some(pre.span)
                && self.post_span == Some(latest.wire.span)
                && self.auxiliary.proves_au_cell(*pre_latest, latest.wire)))
        {
            self.join_diagnostic =
                if pre_latest.clock != latest.wire.clock || !matches!(pre_latest.clock, 1 | 2) {
                    JoinStage::ClockKindMismatch
                } else {
                    JoinStage::ClockOriginUnproved
                };
            let aux = [pre_latest, &latest.wire].map(|p| p.auxiliary_source().is_some());
            self.origin_facts = time_join_diagnostic::OriginFacts::from_values(
                [pre_latest.latency_known, latest.wire.latency_known],
                [pre_latest.clock_origin, latest.wire.clock_origin],
                [pre_latest.playback_start, latest.wire.playback_start],
                aux,
            );
            self.pre_progress = pre_progress;
            // Retain pass displacement while publications disagree; equal project starts alone
            // cannot prove that two loop passes match.
            self.sound.clear();
            self.point = None;
            self.paired_pre = None;
            self.reason = self.join_diagnostic.unjoined_reason();
            self.reference_window_pending = false;
            self.seeks.clear_pending();
            self.auxiliary.clear_pair_progress();
            history.reset();
            return;
        }
        // Each cell names its own passage: no floor, displacement or clock offset is inferred.
        let named = pre_latest.pass.is_some() && latest.wire.pass.is_some();
        let established = self.pre_span.is_some() && self.post_span.is_some();
        let pre_changed =
            established && (self.pre_span != Some(pre.span) || self.pre_run != pre_latest.run);
        let post_changed = established
            && (self.post_span != Some(latest.wire.span) || self.post_run != latest.wire.run);
        let common_seek = self.seeks.observe(*pre_latest, latest.wire);
        // A one-sided lifecycle change retires every opposite slot published at that boundary;
        // equal endpoints never make old and new data contemporaneous.
        let pre_floor = if self.pre_span != Some(pre.span) {
            0
        } else if post_changed && !pre_changed {
            pre_latest.observed
        } else {
            self.pre_admission_floor
        };
        let post_floor = if self.post_span != Some(latest.wire.span) {
            0
        } else if pre_changed && !post_changed {
            latest.wire.observed
        } else {
            self.post_admission_floor
        };
        if self.pre_span != Some(pre.span) || self.post_span != Some(latest.wire.span) {
            let seeks = std::mem::take(&mut self.seeks);
            *self = Self::default();
            self.seeks = seeks;
            history.reset();
            self.pre_span = Some(pre.span);
            self.post_span = Some(latest.wire.span);
        }
        // Set this after the scope reset; the first real progress of the new
        // PRE must not disappear along with the old comparison state.
        self.pre_progress = pre_progress;
        self.pre_admission_floor = if (pre_changed && post_changed) || common_seek || named {
            0
        } else {
            pre_floor
        };
        self.post_admission_floor = if (pre_changed && post_changed) || common_seek || named {
            0
        } else {
            post_floor
        };
        if self.pre_run != pre_latest.run || self.post_run != latest.wire.run {
            // Publication lag may preserve Active only while a proven point still exists.
            // A changed lineage has no current comparison until a fresh pair is admitted. A pair
            // of one named passage stays what it was until its own age retires it.
            if !(named && established) {
                self.fail(if established {
                    TimeComparisonReason::Missing
                } else {
                    TimeComparisonReason::Waiting
                });
            }
            self.joined_run = self.joined_run.wrapping_add(1).max(1);
            self.pre_run = pre_latest.run;
            self.post_run = latest.wire.run;
        }
        let pre_counts = key_counts(
            pre.points
                .iter()
                .filter(|p| p.run == self.pre_run)
                .filter_map(|p| p.exact_key()),
        );
        let post_counts = key_counts(
            post.iter()
                .filter(|p| p.wire.run == self.post_run)
                .filter_map(|p| p.wire.exact_key()),
        );
        let by_key: HashMap<_, _> = pre
            .points
            .iter()
            .filter(|p| p.run == self.pre_run)
            .filter_map(|p| Some((p.exact_key()?, p)))
            .collect();
        history.set_step_frames(((u64::from(latest.wire.span.sample_rate) + 5) / 10).max(1));
        if named {
            self.passes.reset();
        } else if !self.passes.aligned(*pre_latest, latest.wire) {
            // A side that has not moved back as far as the other is still measuring a previous
            // pass of the same positions. Never subtract two passes.
            self.join_diagnostic = JoinStage::PlaybackPassMismatch;
            self.fail(TimeComparisonReason::Missing);
            return;
        }
        // A contiguous run over one second proves its coordinates were not cycling faster;
        // the candidate must lie in each newest run, with compatible auxiliary provenance.
        let rate = u64::from(latest.wire.span.sample_rate);
        let proved_long = pre_latest
            .continuous_frames
            .min(latest.wire.continuous_frames)
            > rate;
        let post_run = self.post_run;
        let mut stage = JoinStage::JoinWindowMissing;
        for local in post.iter().filter(|p| p.wire.run == post_run) {
            // An earlier match from this batch may already have advanced it.
            if local.wire.observed <= self.last_joined {
                continue;
            }
            let Some(key) = local.wire.exact_key() else {
                continue;
            };
            if pre_counts.get(&key) != Some(&1) || post_counts.get(&key) != Some(&1) {
                continue;
            }
            let Some(remote) = by_key.get(&key) else {
                continue;
            };
            if !(local.wire.comparison_clock_proven(**remote)
                || self.auxiliary.proves_au_cell(**remote, local.wire))
            {
                continue;
            }
            // A PRE slot is used once, never paired to a previous run's equal endpoint.
            if remote.observed <= self.last_consumed_pre
                || remote.observed <= self.pre_admission_floor
                || local.wire.observed <= self.post_admission_floor
            {
                continue;
            }
            if named {
                let passage = remote.pass.zip(local.wire.pass);
                if !passage.is_some_and(|(pre, post)| {
                    PassFacts::same_passage(pre, post, local.wire.span.sample_rate)
                }) {
                    stage = JoinStage::PlaybackPassMismatch;
                    continue;
                }
                self.auxiliary.confirm(**remote, local.wire);
                self.common.observe(
                    remote.observed,
                    local.wire.observed,
                    local.wire.span.sample_rate,
                );
            } else {
                if self.auxiliary.observe_pair(**remote, local.wire) {
                    self.fail(TimeComparisonReason::Missing);
                }
                self.auxiliary.learn(**remote, local.wire, proved_long);
                if !self.auxiliary.allows(**remote, local.wire, proved_long) {
                    stage = JoinStage::AuxiliaryProofPending;
                    continue;
                }
            }
            let proven: [bool; TIME_VALUE_COUNT] =
                std::array::from_fn(|i| self.windows_match(i, **remote, local.wire));
            let values = std::array::from_fn(|i| {
                proven[i]
                    .then(|| difference(local.wire.values[i], remote.values[i]))
                    .flatten()
            });
            stage = if values[0].is_some() {
                JoinStage::ViewCacheReady
            } else if proven[0] {
                JoinStage::SoundCachePending
            } else {
                JoinStage::ApertureIncomplete
            };
            self.sound.observe(**remote, local.wire, values[0]);
            let joined = TimeRawPoint {
                wire: TimeWirePoint {
                    values,
                    crest: proven[0]
                        .then(|| difference(local.wire.crest, remote.crest))
                        .flatten(),
                    ..local.wire
                },
                completed: local.completed,
            };
            let result = MeasureResult {
                lufs_m: values[0],
                lufs_s: values[1],
                true_peak: values[2],
                psr: values[3],
                ..Default::default()
            };
            history.push(
                local.wire.span.epoch,
                local.wire.span.generation,
                self.joined_run,
                local.wire.observed,
                (
                    local.wire.endpoint,
                    match local.wire.clock {
                        1 => CaptureClockSource::ProjectTimeline,
                        2 => CaptureClockSource::AudioRenderTimeline,
                        _ => CaptureClockSource::Unknown,
                    },
                ),
                &result,
                MeterHistoryAux {
                    correlation: values[5],
                    clip_event_count: [0; crate::meter_history::METER_HISTORY_CHANNELS],
                },
            );
            self.last_consumed_pre = remote.observed;
            self.last_joined = local.wire.observed;
            self.last_cutoff = local.wire.observed;
            // A missing PSR after a complete, valid 3 s window is not a warm-up.
            self.reference_window_pending = joined.wire.crest.is_some() && !proven[3];
            self.point = values.iter().any(Option::is_some).then_some(joined);
            self.paired_pre = self.point.as_ref().map(|_| **remote);
            self.reason = if self.point.is_some() {
                TimeComparisonReason::Active
            } else {
                TimeComparisonReason::Waiting
            };
            self.seeks.clear_pending();
        }
        // An endpoint beyond the newest PRE is normal publication lag. A covered but absent,
        // duplicated or incompatible endpoint is confirmed missing; never restore a finite point.
        let valid_latest = latest.wire.exact_key().is_some_and(|key| {
            post_counts.get(&key) == Some(&1)
                && ((pre_counts.get(&key) == Some(&1)
                    && by_key.get(&key).is_some_and(|p| {
                        self.auxiliary.allows(**p, latest.wire, proved_long)
                            && ((p.observed > self.last_consumed_pre
                                && p.observed > self.pre_admission_floor
                                && latest.wire.observed > self.post_admission_floor)
                                || self
                                    .point
                                    .as_ref()
                                    .is_some_and(|p| p.wire.observed == latest.wire.observed))
                    }))
                    || pre_latest
                        .exact_key()
                        .is_some_and(|end| end.0 == key.0 && end.1 < key.1))
        });
        // A named passage needs no such inference: its last pair ages out by itself.
        let awaiting = !named
            && self
                .auxiliary
                .awaiting_calibration(*pre_latest, latest.wire);
        if (!named && !valid_latest) || awaiting {
            self.fail(TimeComparisonReason::Missing);
            stage = if awaiting {
                JoinStage::AuxiliaryProofPending
            } else {
                JoinStage::JoinWindowMissing
            };
        }
        // No newly advancing points is not evidence that an already-ready view failed.
        if self.point.as_ref().and_then(|p| p.wire.values[0]).is_some() {
            stage = JoinStage::ViewCacheReady;
        }
        self.join_diagnostic = stage;
    }
}

include!("time_pair_observation_view.rs");

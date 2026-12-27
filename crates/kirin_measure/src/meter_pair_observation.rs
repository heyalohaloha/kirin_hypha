//! One producer for exact-pair history. Kept separate from transport and serialization.
use super::*;
use crate::pass_facts::{CommonWindow, PassFacts, PassPoint};

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
struct JoinedPoint {
    generation: u64,
    observed_frames: u64,
}

#[derive(Default)]
pub(super) struct DeltaHistoryState {
    pub(super) chain: chain_join::Admission,
    generation: u64,
    next_run_id: u64,
    current_source_run: Option<(u64, u64, u64, u64)>,
    last_joined_axis: Option<(u64, i64, u8)>,
    pair: Option<PairKey>,
    pub(super) history: MeterHistory,
    /// V2 authority can retire a source without erasing the established legacy Δ history.
    /// Allocate its bounded retention only after receiving a qualified TIME publication.
    pub(super) time_history: Option<Box<MeterHistory>>,
    pub(super) time: time_pair::TimeComparisonState,
    pub(super) w5: Option<w5_level_reader::W5LevelDelta>,
    joined_order: VecDeque<JoinedPoint>,
    joined: HashSet<JoinedPoint>,
    consumed_pre_order: VecDeque<JoinedPoint>,
    consumed_pre: HashSet<JoinedPoint>,
    common: CommonWindow,
}

impl DeltaHistoryState {
    pub(super) fn time_history_preparation_ticket(&self) -> Option<u64> {
        self.time_history.is_none().then_some(self.generation)
    }

    pub(super) fn pair_key(&self) -> Option<&PairKey> {
        self.pair.as_ref()
    }

    pub(super) fn ingest_time(
        &mut self,
        pre: Option<&TimePublication>,
        post: &[crate::meter_session::TimeRawPoint],
        prepared: &mut Option<(u64, Box<MeterHistory>)>,
    ) {
        if !pre.is_some_and(TimePublication::valid) {
            self.time.join_diagnostic = JoinStage::PublicationInvalid;
            self.time
                .fail_without_pre(TimeComparisonReason::Incompatible);
            return;
        }
        if self.time_history.is_none()
            && prepared
                .as_ref()
                .is_some_and(|(ticket, _)| *ticket == self.generation)
        {
            self.time_history = prepared.take().map(|(_, history)| history);
        }
        let Some(history) = self.time_history.as_mut() else {
            // A concurrent RESET/pair change retired the prepared allocation. Next IO tick
            // prepares the new generation without reviving the old one or blocking a UI reader.
            self.time.join_diagnostic = JoinStage::AuthorityChanged;
            self.time.fail_without_pre(TimeComparisonReason::Waiting);
            return;
        };
        self.time.ingest(pre, post, history);
    }

    pub(super) fn bind(&mut self, pair: PairKey) {
        if self.pair.as_ref() == Some(&pair) {
            return;
        }
        self.pair = Some(pair);
        self.discard();
    }

    pub(super) fn clear_pair(&mut self) {
        if self.pair.take().is_some() {
            self.discard();
        }
    }

    pub(super) fn clear_if_different_target(&mut self, target: &MeterHistoryTarget) {
        if self.pair.as_ref().is_some_and(|pair| {
            pair.instance_id != target.pre_instance_id
                || pair.instance_dir != target.instance_dir
                || pair.post_binding != target.post_binding
        }) {
            self.clear_pair();
        }
    }

    pub(super) fn reset(&mut self) {
        self.discard();
    }

    fn discard(&mut self) {
        self.generation = self.generation.wrapping_add(1).max(1);
        self.chain.clear(self.generation);
        self.next_run_id = 0;
        self.current_source_run = None;
        self.last_joined_axis = None;
        self.history.reset();
        self.time_history = None;
        self.time = time_pair::TimeComparisonState::default();
        self.w5 = None;
        self.joined_order.clear();
        self.joined.clear();
        self.consumed_pre_order.clear();
        self.consumed_pre.clear();
        self.common.clear();
    }

    pub(super) fn ingest_published(
        &mut self,
        pre: &Publication,
        post: &[MeterHistoryEntry],
        passes: &[PassPoint],
    ) {
        self.join(&pre.points, post, passes, pre.sample_rate);
    }

    #[cfg(test)]
    pub(super) fn ingest(
        &mut self,
        pre: &[WirePoint],
        post: &[MeterHistoryEntry],
        sample_rate: u32,
    ) {
        self.join(pre, post, &[], sample_rate);
    }

    pub(super) fn join(
        &mut self,
        pre: &[WirePoint],
        post: &[MeterHistoryEntry],
        passes: &[PassPoint],
        sample_rate: u32,
    ) {
        let available_pre: Vec<_> = pre
            .iter()
            .filter(|point| {
                !self.consumed_pre.contains(&JoinedPoint {
                    generation: point.generation,
                    observed_frames: point.observed_frames,
                })
            })
            .collect();
        let pre_counts = key_counts(available_pre.iter().map(|point| wire_key(point)));
        let post_counts = key_counts(
            post.iter()
                .filter(|point| {
                    !self.joined.contains(&JoinedPoint {
                        generation: point.generation,
                        observed_frames: point.last_observed_frames,
                    })
                })
                .filter_map(history_key),
        );
        // Both sides name their passage: join by it, however often a LOOP repeats the position.
        // An older PRE names none, and one position seen once on each side remains its proof.
        let named = !passes.is_empty() && pre.iter().any(|point| point.pass.is_some());

        for post_point in post {
            let joined_id = JoinedPoint {
                generation: post_point.generation,
                observed_frames: post_point.last_observed_frames,
            };
            if self.joined.contains(&joined_id) {
                continue;
            }
            let Some(key) = history_key(post_point) else {
                continue;
            };
            if !named && (pre_counts.get(&key) != Some(&1) || post_counts.get(&key) != Some(&1)) {
                continue;
            }
            let post_pass = pass_at(passes, post_point.last_observed_frames);
            let mut same = available_pre.iter().copied().filter(|pre_point| {
                wire_key(pre_point) == key
                    && !self.consumed_pre.contains(&JoinedPoint {
                        generation: pre_point.generation,
                        observed_frames: pre_point.observed_frames,
                    })
                    && (!named
                        || pre_point.pass.zip(post_pass).is_some_and(|(pre, post)| {
                            PassFacts::same_passage(pre, post, sample_rate)
                        }))
            });
            let (Some(pre_point), None) = (same.next(), same.next()) else {
                continue;
            };
            if self
                .last_joined_axis
                .is_some_and(|(observed, _, _)| post_point.last_observed_frames <= observed)
            {
                continue;
            }
            let source_run = (
                pre_point.generation,
                pre_point.run_id,
                post_point.generation,
                post_point.run_id,
            );
            let expected_step = ((u64::from(sample_rate) + 5) / 10).max(1);
            let continuous = self
                .last_joined_axis
                .is_some_and(|(observed, endpoint, source)| {
                    post_point.last_observed_frames.saturating_sub(observed) == expected_step
                        && post_point
                            .last_timeline_endpoint_samples
                            .is_some_and(|current| {
                                current.saturating_sub(endpoint) == expected_step as i64
                            })
                        && source == key.0
                });
            if self.current_source_run != Some(source_run) || !continuous {
                self.current_source_run = Some(source_run);
                self.next_run_id = self.next_run_id.wrapping_add(1).max(1);
            }
            let post_observed = post_point.last_observed_frames;
            self.common
                .observe(pre_point.observed_frames, post_observed, sample_rate);
            // Both windows must hold the same measured audio. A side that has just been reset
            // still fills its window with silence, which is no difference the chain made.
            let difference_over = |milliseconds: u64, post: Option<f64>, pre: Option<f64>| {
                let frames = (u64::from(sample_rate) * milliseconds).div_ceil(1_000);
                (!named
                    || pre_point.pass.zip(post_pass).is_some_and(|(pre, post)| {
                        self.common.covers(pre, post, post_observed, frames)
                    }))
                .then(|| difference(post, pre))
                .flatten()
            };
            let delta = MeasureResult {
                lufs_m: difference_over(400, post_point.lufs_m.mean, pre_point.lufs_m),
                lufs_s: difference_over(3_000, post_point.lufs_s.mean, pre_point.lufs_s),
                true_peak: difference_over(400, post_point.true_peak.mean, pre_point.true_peak),
                psr: difference_over(3_000, post_point.psr.mean, pre_point.psr),
                ..MeasureResult::default()
            };
            let correlation =
                difference_over(3_000, post_point.correlation.mean, pre_point.correlation);
            self.history.push(
                // Δ は POST の測定区間に属する。POST が別 layout / rate で作り直されたら、
                // その前後の Δ は同じ測定の続きではない。
                post_point.measurement_epoch,
                self.generation.max(1),
                self.next_run_id,
                post_point.last_observed_frames,
                (
                    post_point.last_timeline_endpoint_samples,
                    post_point.timeline_source,
                ),
                &delta,
                MeterHistoryAux {
                    correlation,
                    clip_event_count: [0; crate::meter_history::METER_HISTORY_CHANNELS],
                },
            );
            self.last_joined_axis = Some((post_point.last_observed_frames, key.1, key.0));
            self.remember_joined(joined_id);
            self.remember_consumed_pre(JoinedPoint {
                generation: pre_point.generation,
                observed_frames: pre_point.observed_frames,
            });
        }
    }

    fn remember_joined(&mut self, point: JoinedPoint) {
        self.joined.insert(point);
        self.joined_order.push_back(point);
        while self.joined_order.len() > JOINED_POINT_CAPACITY {
            if let Some(oldest) = self.joined_order.pop_front() {
                self.joined.remove(&oldest);
            }
        }
    }

    fn remember_consumed_pre(&mut self, point: JoinedPoint) {
        self.consumed_pre.insert(point);
        self.consumed_pre_order.push_back(point);
        while self.consumed_pre_order.len() > JOINED_POINT_CAPACITY {
            if let Some(oldest) = self.consumed_pre_order.pop_front() {
                self.consumed_pre.remove(&oldest);
            }
        }
    }
}

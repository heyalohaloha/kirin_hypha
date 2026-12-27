//! Direct Meter Session input, bound to producer-side activity.
use super::*;
use crate::watch_playback_pass::w5::meter_window::W5WindowTracker;

#[derive(Default)]
pub(super) struct WatchDrain {
    pub samples: usize,
    pub fed: bool,
}

#[allow(clippy::too_many_arguments)]
pub(super) fn drain_watch_into_raw_pre_roll(
    consumer: &mut MeasureSampleConsumer,
    tracker: &RecordTakeTracker,
    history: &mut RawPreRollHistory,
    scratch: &mut Vec<f64>,
    native_frames_total: &mut u64,
    consumed_samples: &mut u64,
    n_channels: usize,
    sample_rate: u32,
    chunk_limit_samples: usize,
    signal_state: &crate::SignalStateWord,
    meter_session: Option<&Arc<Mutex<MeterSession>>>,
    meter_session_publication: Option<&Arc<MeterSessionPublication>>,
    resume: &mut Option<WatchResume>,
    until: Option<u64>,
) -> WatchDrain {
    drain_watch_with_progress(
        consumer,
        tracker,
        history,
        scratch,
        native_frames_total,
        consumed_samples,
        n_channels,
        sample_rate,
        chunk_limit_samples,
        signal_state,
        meter_session,
        meter_session_publication,
        resume,
        until,
        |_| {},
    )
}

#[allow(clippy::too_many_arguments)]
pub(super) fn drain_watch_with_progress(
    consumer: &mut MeasureSampleConsumer,
    tracker: &RecordTakeTracker,
    history: &mut RawPreRollHistory,
    scratch: &mut Vec<f64>,
    native_frames_total: &mut u64,
    consumed_samples: &mut u64,
    n_channels: usize,
    sample_rate: u32,
    chunk_limit_samples: usize,
    signal_state: &crate::SignalStateWord,
    meter_session: Option<&Arc<Mutex<MeterSession>>>,
    meter_session_publication: Option<&Arc<MeterSessionPublication>>,
    resume: &mut Option<WatchResume>,
    until: Option<u64>,
    mut progressed: impl FnMut(usize),
) -> WatchDrain {
    let mut drained = WatchDrain::default();
    loop {
        resume_watch_index(resume, native_frames_total);
        let available = consumer
            .slots()
            .min(chunk_limit_samples)
            .min(until.map_or(usize::MAX, |cutover| {
                samples_until_cursor_limit(*consumed_samples, cutover)
            }))
            .min(watch_chunk_limit(resume, *native_frames_total, n_channels));
        let plan = capture_chunk_plan(
            tracker,
            *native_frames_total,
            available,
            n_channels,
            sample_rate,
        );
        if plan.sample_count == 0 {
            break;
        }
        let watched_sample_start = *consumed_samples;
        scratch.clear();
        for _ in 0..plan.sample_count {
            let Ok(sample) = consumer.pop() else {
                break;
            };
            *consumed_samples = (*consumed_samples).saturating_add(1);
            scratch.push(sample as f64);
        }
        let frames = (scratch.len() / n_channels.max(1)) as u64;
        if frames == 0 {
            break;
        }
        let feed = MeterFeed {
            tracker,
            session: meter_session,
            publication: meter_session_publication,
            n_channels,
            fallback_active: load_signal_state(signal_state) == SignalState::Active,
        };
        if scratch.iter().any(|sample| !sample.is_finite()) {
            history.clear();
            feed.reject_nonfinite();
        } else {
            let _ = history.append_f64(trusted_pre_roll_epoch(plan), *native_frames_total, scratch);
            drained.fed |= feed.feed_watch(
                scratch,
                *native_frames_total,
                plan,
                consumer,
                watched_sample_start,
            );
        }
        drained.samples += scratch.len();
        *native_frames_total = (*native_frames_total).saturating_add(frames);
        progressed(scratch.len());
    }
    drained
}

pub(super) fn feed_meter_session(
    meter_session: Option<&Arc<Mutex<MeterSession>>>,
    publication: Option<&Arc<MeterSessionPublication>>,
    direct_active_samples: &[f64],
    clock: MeterClockStart,
    watch_realtime: bool,
) -> bool {
    feed_meter_session_with_w5(
        meter_session,
        publication,
        direct_active_samples,
        clock,
        watch_realtime,
        |w5, frames| w5.accept_active(frames, None),
    )
}

fn feed_meter_session_with_w5(
    meter_session: Option<&Arc<Mutex<MeterSession>>>,
    publication: Option<&Arc<MeterSessionPublication>>,
    direct_active_samples: &[f64],
    clock: MeterClockStart,
    watch_realtime: bool,
    evidence: impl FnOnce(&mut W5WindowTracker, u64),
) -> bool {
    if direct_active_samples.is_empty() {
        return false;
    }
    #[cfg(test)]
    worker_probe::feed(direct_active_samples, clock);
    if let Some(session) = meter_session {
        let mut session = crate::sync_recovery::lock_recover(session, "MeterSession active push");
        let accepted = session.push_active_at_with_w5(direct_active_samples, clock, evidence);
        if let Some(publication) = publication {
            // Publish while the session mutation is still serialized. Otherwise an explicit
            // CLEAR can publish its cleared holds and then be overwritten by this older frame.
            publication.publish_meter_feed(session.snapshot(), watch_realtime && accepted);
            if watch_realtime && accepted {
                let (channels, pair, rate) = session.stereo_input();
                let now = std::time::Instant::now();
                publication
                    .space
                    .push(direct_active_samples, channels, pair, rate, now);
            } else {
                publication.space.clear();
            }
        }
        accepted
    } else {
        false
    }
}

pub(super) fn retire_w5(meter_session: Option<&Arc<Mutex<MeterSession>>>) {
    if let Some(session) = meter_session {
        crate::sync_recovery::lock_recover(session, "W5 transport boundary").retire_w5();
    }
}

pub(super) fn pause_meter_session(
    meter_session: Option<&Arc<Mutex<MeterSession>>>,
    publication: Option<&Arc<MeterSessionPublication>>,
) {
    if let Some(session) = meter_session {
        let mut session = crate::sync_recovery::lock_recover(session, "MeterSession pause");
        session.pause();
        if let Some(publication) = publication {
            publication.space.clear();
            publication.publish(session.snapshot());
        }
    }
}

pub(super) struct MeterFeed<'a> {
    pub tracker: &'a RecordTakeTracker,
    pub session: Option<&'a Arc<Mutex<MeterSession>>>,
    pub publication: Option<&'a Arc<MeterSessionPublication>>,
    pub n_channels: usize,
    pub fallback_active: bool,
}

impl MeterFeed<'_> {
    pub(super) fn reject_missing_input(&self) {
        if let Some(session) = self.session {
            let mut session =
                crate::sync_recovery::lock_recover(session, "MeterSession missing PCM");
            session.cut_missing_input();
            if let Some(publication) = self.publication {
                publication.space.clear();
                publication.publish_meter_feed(session.snapshot(), false);
            }
        }
    }

    pub(super) fn reject_nonfinite(&self) {
        if let Some(session) = self.session {
            let mut session =
                crate::sync_recovery::lock_recover(session, "MeterSession invalid PCM");
            session.cut_nonfinite_span();
            if let Some(publication) = self.publication {
                publication.space.clear();
                publication.publish_meter_feed(session.snapshot(), false);
            }
        }
    }

    pub(super) fn feed(
        &self,
        samples: &[f64],
        captured_before: u64,
        plan: capture_plan::CaptureChunkPlan,
        prefix_samples: usize,
    ) -> bool {
        self.feed_inner(samples, captured_before, plan, prefix_samples, None)
    }

    pub(super) fn feed_watch(
        &self,
        samples: &[f64],
        captured_before: u64,
        plan: capture_plan::CaptureChunkPlan,
        consumer: &mut MeasureSampleConsumer,
        start: u64,
    ) -> bool {
        self.feed_inner(samples, captured_before, plan, 0, Some((consumer, start)))
    }

    pub(super) fn feed_measured(
        &self,
        samples: &[f64],
        captured_before: u64,
        plan: capture_plan::CaptureChunkPlan,
        prefix_samples: usize,
        watch: Option<(&mut MeasureSampleConsumer, u64)>,
    ) -> bool {
        match watch
            .and_then(|(consumer, end)| Some((consumer, end.checked_sub(samples.len() as u64)?)))
        {
            Some((consumer, start)) if prefix_samples == 0 => {
                self.feed_watch(samples, captured_before, plan, consumer, start)
            }
            _ => self.feed(samples, captured_before, plan, prefix_samples),
        }
    }

    fn feed_inner(
        &self,
        samples: &[f64],
        captured_before: u64,
        plan: capture_plan::CaptureChunkPlan,
        prefix_samples: usize,
        mut watch: Option<(&mut MeasureSampleConsumer, u64)>,
    ) -> bool {
        let channels = self.n_channels.max(1);
        let prefix = prefix_samples.min(samples.len());
        if self.session.is_none() {
            return false;
        }
        if !samples.len().is_multiple_of(channels) || !prefix.is_multiple_of(channels) {
            self.reject_missing_input();
            return false;
        }
        // The worker's prior accepted chunk end is compared to the next producer-owned
        // ordinal. Intentionally excluded prefix is still an observed capture span here.
        if let Some(session) = self.session {
            let mut session =
                crate::sync_recovery::lock_recover(session, "MeterSession accepted frame ledger");
            if session.note_capture_chunk(
                plan.accepted_capture_start,
                (samples.len() / channels) as u64,
                plan.missing_before,
            ) {
                if let Some(publication) = self.publication {
                    publication.publish_meter_feed(session.snapshot(), false);
                }
            }
        }
        let before = captured_before.saturating_add((prefix / channels) as u64);
        let after = before.saturating_add(((samples.len() - prefix) / channels) as u64);
        let mut fed = false;
        let mut visit = |start: u64, end: u64, active: bool| {
            if active {
                let first = prefix + (start - before) as usize * channels;
                let last = prefix + (end - before) as usize * channels;
                let meter_clock = plan.meter_clock_start((first / channels) as u64);
                let realtime = plan.watch_realtime && !self.tracker.watch_block_is_offline();
                if let Some((MeasureSampleConsumer::Watch(consumer), watched_start)) =
                    watch.as_mut().filter(|_| realtime && prefix == 0)
                {
                    let bounds = watched_start
                        .checked_add(first as u64)
                        .zip(watched_start.checked_add(last as u64));
                    fed |= feed_meter_session_with_w5(
                        self.session,
                        self.publication,
                        &samples[first..last],
                        meter_clock,
                        realtime,
                        |ledger, frames| {
                            let Some((begin, end)) = bounds else {
                                ledger.accept_active(frames, None);
                                return;
                            };
                            let stride = channels as u64;
                            if !begin.is_multiple_of(stride) || !end.is_multiple_of(stride) {
                                ledger.accept_active(frames, None);
                                return;
                            }
                            consumer.visit_popped(begin, end, |start, stop, evidence| {
                                let offset = (start - begin) / stride;
                                let reported = meter_clock
                                    .position_samples
                                    .zip(i64::try_from(offset).ok())
                                    .and_then(|(position, offset)| position.checked_add(offset));
                                let evidence = evidence.filter(|span| {
                                    meter_clock.source == CaptureClockSource::ProjectTimeline
                                        && meter_clock.epoch
                                            == Some(span.identity.local_capture_epoch)
                                        && reported == Some(span.project_start)
                                });
                                ledger.accept_active((stop - start) / stride, evidence);
                            });
                        },
                    );
                } else {
                    fed |= feed_meter_session(
                        self.session,
                        self.publication,
                        &samples[first..last],
                        meter_clock,
                        realtime,
                    );
                }
            } else {
                pause_meter_session(self.session, self.publication);
            }
        };
        if let Some(edges) = self.tracker.meter_activity_snapshot() {
            edges.for_each_range(before, after, self.fallback_active, &mut visit);
        } else if before < after {
            visit(before, after, self.fallback_active);
        }
        fed
    }
}

#[cfg(test)]
#[path = "meter_feed_gate_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "meter_watch_feed_tests.rs"]
mod watch_tests;

#[cfg(test)]
#[path = "measure_preparation_drain_tests.rs"]
mod preparation_tests;

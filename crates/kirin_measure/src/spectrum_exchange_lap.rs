//! Compare transport increments from the last admitted PRE/POST observation.
use super::{PostSession, PRESENTATION_HOLD};
use crate::pass_facts::PassFacts;
use crate::spectrum::SPECTRUM_PRESENTATION_HZ;
use crate::spectrum_runtime::{SpectrumCycle, SpectrumHistory, SpectrumLapOrigin};
use std::time::{Duration, Instant};

impl PostSession {
    /// The last exact pair is still on its bounded lease.
    pub(super) fn presented_within_hold(&self, now: std::time::Instant) -> bool {
        self.last_presented_at
            .is_some_and(|presented| now.saturating_duration_since(presented) < PRESENTATION_HOLD)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Side {
    transport: SpectrumLapOrigin,
    selection_generation: u64,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(in crate::spectrum_exchange) struct LapPair {
    post: Side,
    pre: Side,
}

#[derive(Clone, Copy)]
pub(in crate::spectrum_exchange) struct FirstLap {
    anchor: LapPair,
    lap_samples: Option<u64>,
    waiting_since: Option<Instant>,
}

impl LapPair {
    pub(super) fn observe(post: &SpectrumHistory, pre: &SpectrumHistory) -> Option<Self> {
        let side = |history: &SpectrumHistory| {
            Some(Side {
                transport: history.lap_origin()?,
                selection_generation: history.newest()?.generation,
            })
        };
        Some(Self {
            post: side(post)?,
            pre: side(pre)?,
        })
    }

    /// Both newest windows name when their last sample arrived: that decides whether the two
    /// sides are in one pass, however late PRE publishes. `None`: an older PRE names nothing.
    fn heard_together(post: &SpectrumHistory, pre: &SpectrumHistory) -> Option<bool> {
        let (post_end, pre_end) = (post.newest()?, pre.newest()?);
        let rate = post_end.sample_rate;
        let (heard, pre_heard) = (post.heard_ns()?, pre.heard_ns()?);
        // Move POST's moment to PRE's position inside the pass both would then share.
        let apart = i128::from(post_end.presentation_end_samples)
            - i128::from(pre_end.presentation_end_samples);
        let at = i128::from(heard) - apart * 1_000_000_000 / i128::from(rate.max(1));
        let (start, end, _) = post.continuity_span()?;
        // A pass POST has not seen return is at least as long as what it has heard straight.
        let straight = end.abs_diff(start);
        let returned = post.local_cycle.map_or(straight, |cycle| cycle.samples);
        let facts = |at, run| PassFacts {
            at,
            run,
            heard: 0,
            returned,
        };
        Some(PassFacts::same_passage(
            facts(pre_heard, straight),
            facts(u64::try_from(at).ok()?, straight),
            rate,
        ))
    }

    /// An observed wrap cannot establish the first shared occurrence from
    /// two independently started counters.
    pub(super) fn has_observed_wrap(self) -> bool {
        self.post.transport.lap != 0 || self.pre.transport.lap != 0
    }

    pub(super) fn first_pair_shares_a_pass(
        self,
        first: &mut Option<FirstLap>,
        (local, remote): (Option<&SpectrumHistory>, Option<&SpectrumHistory>),
        ends: Option<(i64, i64)>,
        rate: u32,
        now: Instant,
        live_lap: u64,
    ) -> bool {
        let heard = local
            .zip(remote)
            .and_then(|(post, pre)| Self::heard_together(post, pre));
        heard.unwrap_or_else(|| {
            let cycle = local.and_then(|history| history.local_cycle);
            self.first_pair_proven(first, ends, rate, now, cycle, live_lap)
        })
    }

    /// Sender-local counters need a common advance. Never move the anchor to
    /// the intermediate publication when just one side has crossed the seam.
    pub(super) fn first_pair_proven(
        self,
        first: &mut Option<FirstLap>,
        ends: Option<(i64, i64)>,
        rate: u32,
        now: Instant,
        cycle: Option<SpectrumCycle>,
        live_lap: u64,
    ) -> bool {
        let cadence = rate / SPECTRUM_PRESENTATION_HZ;
        let lap_samples = cycle.map(|span| span.samples);
        let close = ends.is_some() && !ends_apart(ends, rate);
        if let Some(prior) = first {
            let samples = lap_samples.unwrap_or(0).saturating_add(u64::from(cadence));
            let limit = Duration::from_secs_f64(samples as f64 / f64::from(rate));
            let expired = prior
                .waiting_since
                .is_some_and(|start| now.saturating_duration_since(start) > limit);
            let same_cycle = prior.lap_samples.is_none() || prior.lap_samples == lap_samples;
            if !expired && same_cycle {
                match self.advances_from(prior.anchor) {
                    Some((post, pre)) if post == pre => return close && post > 0,
                    Some((post, pre)) if post.abs_diff(pre) == 1 => {
                        prior.waiting_since.get_or_insert(now);
                        return false;
                    }
                    _ => {}
                }
            }
        }

        // A completed FULL tail can stay published while the next FFT fills.
        // PRE has no live counter on the wire. Its last grid point alone cannot
        // establish that it is ahead of POST. A retired POST tail is local.
        let straddling = ends.zip(cycle).is_some_and(|((post, pre), span)| {
            let pre_at_tail = pre.saturating_add(i64::from(cadence)) > span.end;
            let post_retired = live_lap > self.post.transport.lap;
            let distance = post.abs_diff(pre).saturating_mul(2);
            (post < pre && pre_at_tail)
                || (post > pre && post_retired)
                || distance > span.samples
                || (distance == span.samples && post < pre)
        });
        *first = (close && !straddling).then_some(FirstLap {
            anchor: self,
            lap_samples,
            waiting_since: None,
        });
        false
    }

    pub(super) fn both_fresh_unwrapped_from(self, previous: Self) -> bool {
        !self.has_observed_wrap()
            && self.post.transport.origin != previous.post.transport.origin
            && self.pre.transport.origin != previous.pre.transport.origin
    }

    /// A new sender-local origin marks a rebuild even when its ordinal is still zero.
    pub(super) fn origin_changed_from(self, previous: Self) -> bool {
        self.post.transport.origin != previous.post.transport.origin
            || self.pre.transport.origin != previous.pre.transport.origin
    }

    pub(super) fn advances_equally_from(self, previous: Self) -> bool {
        self.advances_from(previous)
            .is_some_and(|(post, pre)| post == pre)
    }

    fn advances_from(self, previous: Self) -> Option<(u64, u64)> {
        let advance = |newest: Side, prior: Side| {
            if newest.selection_generation != prior.selection_generation
                || newest.transport.origin != prior.transport.origin
                || newest.transport.lap == u64::MAX
            {
                return None;
            }
            newest.transport.lap.checked_sub(prior.transport.lap)
        };
        advance(self.post, previous.post).zip(advance(self.pre, previous.pre))
    }
}

/// Publication lags by a few frames; across a wrap the two newest ends are nearly a cycle apart.
pub(super) fn ends_apart(newest_ends: Option<(i64, i64)>, sample_rate: u32) -> bool {
    newest_ends.is_some_and(|(post, pre)| post.abs_diff(pre) > u64::from(sample_rate) / 5)
}

/// Both exact producers have demonstrably emitted a new, unwrapped window
/// under the current request. Neither old origin can confirm a handover.
pub(super) fn spectrum_pair_has_fresh_unwrapped_windows(
    session: &PostSession,
    post: &SpectrumHistory,
    pre: &SpectrumHistory,
) -> bool {
    let Some(previous) = session.spectrum_wrap.and_then(|window| window.observed) else {
        return false;
    };
    LapPair::observe(post, pre).is_some_and(|current| current.both_fresh_unwrapped_from(previous))
        && post.frames().rev().any(|post_frame| {
            pre.matching_presentation_end(post_frame.presentation_end_samples)
                .is_some_and(|pre_frame| post_frame.compatible_with(pre_frame))
        })
}

#[cfg(test)]
mod tests {
    use super::*;
    use uuid::Uuid;

    const CYCLE: SpectrumCycle = SpectrumCycle {
        samples: 9_600,
        end: 9_600,
    };

    fn pair() -> LapPair {
        let side = |lap| Side {
            transport: SpectrumLapOrigin {
                origin: Uuid::new_v4(),
                lap,
            },
            selection_generation: 7,
        };
        LapPair {
            post: side(3),
            pre: side(1),
        }
    }

    fn observe(pair: LapPair, first: &mut Option<FirstLap>, now: Instant) -> bool {
        pair.first_pair_proven(first, Some((6400, 4800)), 48_000, now, Some(CYCLE), 0)
    }

    #[test]
    fn wrap_deadline_includes_one_publication_and_does_not_slide_on_repeated_reads() {
        let start = Instant::now();
        let limit = Duration::from_secs_f64(11_200.0 / 48_000.0);
        for post_leads in [false, true] {
            let mut pair = pair();
            let mut first = None;
            assert!(!observe(pair, &mut first, start));
            let wait = start + Duration::from_millis(70);
            if post_leads {
                pair.post.transport.lap += 1;
            } else {
                pair.pre.transport.lap += 1;
            }
            assert!(!observe(pair, &mut first, wait));
            assert!(!observe(pair, &mut first, wait + limit));
            if post_leads {
                pair.pre.transport.lap += 1;
            } else {
                pair.post.transport.lap += 1;
            }
            let mut at_limit = first;
            assert!(observe(pair, &mut at_limit, wait + limit));
            let late = wait + limit + Duration::from_nanos(1);
            assert!(!observe(pair, &mut first, late));
            assert_eq!(first.unwrap().anchor, pair);
            pair.post.transport.lap += 1;
            pair.pre.transport.lap += 1;
            assert!(observe(pair, &mut first, late + Duration::from_millis(200)));
        }
    }

    #[test]
    fn an_unmatched_tail_is_not_a_first_anchor_at_a_shifted_loop_boundary() {
        let now = Instant::now();
        let pair = pair();
        for base in [-48_000, 48_000] {
            let span = SpectrumCycle {
                samples: 9_600,
                end: base + 9_975,
            };
            let mut first = None;
            for (post, pre, live) in [(8000, 9600, 3), (9600, 8000, 4)] {
                assert!(!pair.first_pair_proven(
                    &mut first,
                    Some((base + post, base + pre)),
                    48_000,
                    now,
                    Some(span),
                    live,
                ));
                assert!(first.is_none());
            }
            assert!(!pair.first_pair_proven(
                &mut first,
                Some((base + 6400, base + 8000)),
                48_000,
                now,
                Some(span),
                3,
            ));
            assert_eq!(first.unwrap().anchor, pair);
        }
    }

    #[test]
    fn a_missed_shared_read_does_not_replace_the_anchor_while_one_side_leads() {
        let now = Instant::now();
        let mut pair = pair();
        let mut first = None;
        assert!(!observe(pair, &mut first, now));
        let anchor = pair;
        pair.post.transport.lap += 2;
        pair.pre.transport.lap += 1;
        assert!(!observe(pair, &mut first, now));
        assert_eq!(first.unwrap().anchor, anchor);
        pair.pre.transport.lap += 1;
        assert!(observe(pair, &mut first, now + Duration::from_millis(34)));
    }

    #[test]
    fn first_wrap_rejects_a_changed_origin_generation_or_cycle_and_a_second_lone_wrap() {
        let now = Instant::now();
        let mut pair = pair();
        let mut first = None;
        assert!(!observe(pair, &mut first, now));
        pair.post.transport.lap += 1;
        assert!(!observe(pair, &mut first, now));
        let mut next = pair;
        next.pre.transport.lap += 1;
        for side in [false, true] {
            for generation in [false, true] {
                let mut changed = next;
                let producer = if side {
                    &mut changed.post
                } else {
                    &mut changed.pre
                };
                if generation {
                    producer.selection_generation += 1;
                } else {
                    producer.transport.origin = Uuid::new_v4();
                }
                let mut pending = first;
                assert!(!observe(changed, &mut pending, now));
                assert_eq!(pending.unwrap().anchor, changed);
            }
        }
        let mut sought = first;
        assert!(!next.first_pair_proven(
            &mut sought,
            Some((6400, 4800)),
            48_000,
            now,
            Some(SpectrumCycle {
                samples: 24_000,
                end: 24_000
            }),
            0
        ));
        assert_eq!(sought.unwrap().anchor, next);
        pair.post.transport.lap += 1;
        assert!(!observe(pair, &mut first, now));
        assert_eq!(first.unwrap().anchor, pair);
    }
}

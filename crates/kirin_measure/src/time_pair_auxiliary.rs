//! Optional continuous-clock calibration for the existing exact TIME join.
use crate::meter_session::TimeWirePoint;

#[derive(Default)]
pub(super) struct Alignment {
    sources: [Option<u8>; 2],
    established: Option<i128>,
    pending: Option<Probe>,
    recovery_floor: Option<[u64; 2]>,
    previous_pair: Option<[TimeWirePoint; 2]>,
}

#[derive(Clone, Copy)]
struct Probe {
    run: [u64; 2],
    observed: [u64; 2],
    endpoint: i64,
    offset: i128,
    cells: u32,
}

/// Matched cells in a row that confirm an offset, and one that another pass could also explain.
const CONFIRMING_CELLS: u32 = 2;
const REPLACING_CELLS: u32 = 10;

impl Alignment {
    pub(super) fn observe_sources(&mut self, pre: TimeWirePoint, post: TimeWirePoint) {
        for (index, new) in [pre.auxiliary_source(), post.auxiliary_source()]
            .into_iter()
            .enumerate()
        {
            if let Some(new) = new {
                if self.sources[index] != Some(new) {
                    self.established = None;
                    self.clear_pair_progress();
                    self.sources[index] = Some(new);
                }
            }
        }
    }

    /// Call only after the TIME join admits both exact clock cells. Their
    /// publications can be a tick apart; tail-to-tail comparison is not proof.
    pub(super) fn observe_pair(&mut self, pre: TimeWirePoint, post: TimeWirePoint) -> bool {
        let current = [pre, post];
        if self.previous_pair.is_some_and(|prior| {
            pre.observed <= prior[0].observed || post.observed <= prior[1].observed
        }) {
            return false;
        }
        // Observe AUX provenance at the paired endpoint, not on an unmatched
        // newer publication which may have recovered before this pair.
        self.observe_sources(pre, post);
        let prior = self.previous_pair.replace(current);
        prior.is_some_and(|previous| self.observe_absence(previous, current))
    }

    /// Both cells are known to be one passage, so one pair already names the two clocks' offset.
    pub(super) fn confirm(&mut self, pre: TimeWirePoint, post: TimeWirePoint) {
        self.observe_sources(pre, post);
        self.previous_pair = Some([pre, post]);
        self.recovery_floor = None;
        self.clear_pending();
        if let Some(offset) = post.auxiliary_offset_from(pre) {
            self.established = Some(offset);
        }
    }

    pub(super) fn clear_pair_progress(&mut self) {
        self.previous_pair = None;
        self.clear_pending();
    }

    /// Two complete, matched and advancing cells prove an AUX outage, not a
    /// single incomplete/mixed cell, a stop, or polling the same publication.
    fn observe_absence(&mut self, prior: [TimeWirePoint; 2], current: [TimeWirePoint; 2]) -> bool {
        if self.established.is_none()
            || self.sources[0].is_none()
            || self.sources[0] != self.sources[1]
        {
            return false;
        }
        let step = ((u64::from(current[1].span.sample_rate) + 5) / 10).max(1);
        let adjacent = |a: TimeWirePoint, b: TimeWirePoint| {
            a.span == b.span
                && a.run == b.run
                && a.clock == b.clock
                && a.exact_key().is_some()
                && b.exact_key().is_some()
                && a.continuous_frames >= step
                && b.continuous_frames >= step
                && b.observed.checked_sub(a.observed) == Some(step)
                && a.endpoint
                    .zip(b.endpoint)
                    .is_some_and(|(a, b)| b.checked_sub(a) == i64::try_from(step).ok())
        };
        if prior[0].exact_key() != prior[1].exact_key()
            || current[0].exact_key() != current[1].exact_key()
            || !prior[0].comparison_clock_proven(prior[1])
            || !adjacent(prior[0], current[0])
            || !adjacent(prior[1], current[1])
        {
            return false;
        }
        let absent = [0, 1].map(|i| {
            prior[i].auxiliary_source().is_none() && current[i].auxiliary_source().is_none()
        });
        if !absent.into_iter().any(|missing| missing) {
            return false;
        }
        self.established = None;
        self.clear_pending();
        self.recovery_floor = Some(current.map(|point| point.observed));
        true
    }

    /// An already calibrated AU render clock can prove this exact cell after transport starts
    /// differ at a real wrap. It must advance with the measured audio on BOTH sides. A seek,
    /// stop, incompatible origin or unmeasured window still cannot donate any old samples.
    pub(super) fn proves_au_cell(&self, pre: TimeWirePoint, post: TimeWirePoint) -> bool {
        let au = Some(crate::AuxiliaryClockSource::AudioUnitRender as u8);
        let advances = |before: TimeWirePoint, after: TimeWirePoint| {
            before.span == after.span
                && after
                    .observed
                    .checked_sub(before.observed)
                    .is_some_and(|frames| {
                        after.auxiliary_offset_from(before) == Some(i128::from(frames))
                    })
        };
        self.established.is_some()
            && self.recovery_floor.is_none()
            && self.sources == [au; 2]
            && pre.auxiliary_source() == au
            && post.auxiliary_source() == au
            && pre.exact_key().is_some()
            && pre.exact_key() == post.exact_key()
            && post.auxiliary_offset_from(pre) == self.established
            && self
                .previous_pair
                .is_some_and(|[a, b]| advances(a, pre) && advances(b, post))
    }

    pub(super) fn awaiting_calibration(&self, pre: TimeWirePoint, post: TimeWirePoint) -> bool {
        self.recovery_floor.is_some() && post.auxiliary_offset_from(pre).is_some()
    }

    /// How many cells must agree before `offset` is this pair's. None: it is another pass.
    ///
    /// A host-wide clock puts PRE and POST within a second of each other. An AU host may instead
    /// count each instance's render samples from its own insertion (Studio Pro), so the distance
    /// is any number, and constant. The caller has already aligned the passes of both sides; an
    /// offset a lagging pass left behind is replaced once the true one has held for a second.
    fn cells_needed(&self, offset: i128, rate: u32) -> Option<u32> {
        let near = |a: i128| a.abs() <= i128::from(rate);
        let own_counters =
            self.sources == [Some(crate::AuxiliaryClockSource::AudioUnitRender as u8); 2];
        match self.established {
            _ if !own_counters => near(offset).then_some(CONFIRMING_CELLS),
            Some(known) if near(known) => near(offset).then_some(CONFIRMING_CELLS),
            Some(known) if !near(offset - known) => Some(REPLACING_CELLS),
            _ => Some(CONFIRMING_CELLS),
        }
    }

    pub(super) fn clear_pending(&mut self) {
        self.pending = None;
    }

    pub(super) fn learn(&mut self, pre: TimeWirePoint, post: TimeWirePoint, proved_long: bool) {
        let Some(offset) = post.auxiliary_offset_from(pre).filter(|_| {
            proved_long
                && self.recovery_floor.is_none_or(|[a, b]| {
                    pre.observed > a
                        && post.observed > b
                        && pre.continuous_frames > u64::from(pre.span.sample_rate)
                        && post.continuous_frames > u64::from(post.span.sample_rate)
                })
        }) else {
            self.clear_pending();
            return;
        };
        let needed = self.cells_needed(offset, post.span.sample_rate);
        let Some(needed) = needed.filter(|_| self.established != Some(offset)) else {
            self.clear_pending();
            return;
        };
        let Some(endpoint) = post.endpoint else {
            return;
        };
        let mut next = Probe {
            run: [pre.run, post.run],
            observed: [pre.observed, post.observed],
            endpoint,
            offset,
            cells: 1,
        };
        let step = ((u64::from(post.span.sample_rate) + 5) / 10).max(1);
        if let Some(last) = self.pending {
            if next.run == last.run && next.observed == last.observed {
                return; // polling the same two cells never makes a second observation
            }
            if next.run == last.run
                && next.offset == last.offset
                && next.endpoint.checked_sub(last.endpoint) == i64::try_from(step).ok()
                && next.observed[0].checked_sub(last.observed[0]) == Some(step)
                && next.observed[1].checked_sub(last.observed[1]) == Some(step)
            {
                next.cells = last.cells + 1;
                if next.cells >= needed {
                    self.established = Some(offset);
                    self.recovery_floor = None;
                    self.clear_pending();
                    return;
                }
            }
        }
        self.pending = Some(next);
    }

    pub(super) fn allows(
        &self,
        pre: TimeWirePoint,
        post: TimeWirePoint,
        proved_long: bool,
    ) -> bool {
        let Some(offset) = post.auxiliary_offset_from(pre) else {
            return true; // absent/mixed authorities retain the already-existing join contract
        };
        if let Some(established) = self.established {
            // Start with the explicitly approved exact option. No inferred native block width.
            offset == established
        } else if self.recovery_floor.is_some() {
            false
        } else {
            !proved_long || offset.abs() <= i128::from(post.span.sample_rate)
        }
    }
}

// One RT-local observation per currently muted POST. This cannot arm PRE,
// grant capture, replace a stop proof, or release the current block.
#[derive(Clone, Copy, Debug)]
pub(super) struct Block {
    clock: u64,
    epoch: u64,
    pre_end: i64,
    start: i64,
    end: i64,
    tick: u64,
    rate: u32,
}
impl Block {
    pub(super) fn new(
        clock: kirin_measure::measure_probe_gate::ProbeRenderClock,
        pre_end: i64,
        frames: u32,
        tick: u64,
        rate: u32,
    ) -> Option<Self> {
        (clock.clock_id != 0
            && clock.epoch != 0
            && pre_end > 0
            && clock.position >= pre_end
            && frames > 0
            && tick != 0
            && rate > 0)
            .then_some(())?;
        Some(Self {
            clock: clock.clock_id,
            epoch: clock.epoch,
            pre_end,
            start: clock.position,
            end: clock.end(frames)?,
            tick,
            rate,
        })
    }
    fn follows(self, prior: Self) -> bool {
        (self.clock, self.epoch, self.pre_end, self.rate, self.start)
            == (
                prior.clock,
                prior.epoch,
                prior.pre_end,
                prior.rate,
                prior.end,
            )
            && self.tick > prior.tick
            && self.tick - prior.tick < 100_000_000
    }
}

#[path = "measure_signal_post_drain.rs"]
mod drain;
pub(in super::super) use drain::{DrainObservation, ShortWindow};
pub(super) use drain::{DrainSignals, DrainWatch};

#[derive(Default)]
pub(super) struct Window(Option<(Block, i64)>);
impl Window {
    pub(super) fn may_request(&self, current: Option<Block>) -> bool {
        let Some((prior, first)) = self.0 else {
            return false;
        };
        current.is_some_and(|b| {
            b.follows(prior) && prior.end.saturating_sub(first) >= i64::from(b.rate)
        })
    }
    pub(super) fn observe(&mut self, block: Option<Block>, independently_quiet: bool) {
        self.0 = block.filter(|_| independently_quiet).map(|b| {
            let first = self
                .0
                .filter(|(prior, _)| b.follows(*prior))
                .map_or(b.start, |(_, first)| first);
            (b, first)
        });
    }
    pub(super) fn reset(&mut self) {
        self.0 = None;
    }
}
impl super::PreparedSignalPost {
    /// Asks for the existing quiet-tail release: actual stopped transport, matched
    /// native PRE end, unchanged exact clock and format, measured delay, the full
    /// existing drain and a new, consecutive second of quiet. The release itself
    /// still clears the block in which it is requested.
    pub(super) fn request_proven_quiet_release(
        &mut self,
        block: &super::PostObservedBlock<'_>,
        rate: u32,
        proven: bool,
        route: super::Route,
    ) -> Option<Block> {
        let current = self.automatic_quiet_block(block, rate, proven);
        if self.auto_quiet.may_request(current) {
            self.mute.request_quiet_tail_release(route);
        }
        current
    }
    pub(super) fn automatic_quiet_block(
        &self,
        block: &super::PostObservedBlock<'_>,
        rate: u32,
        allowed: bool,
    ) -> Option<Block> {
        if !allowed
            || !self
                .signals
                .protected_ready
                .load(std::sync::atomic::Ordering::Acquire)
        {
            return None;
        }
        let (clock, tick) = block.clock.zip(block.callback_ns)?;
        let precise_end = self.signals.confirmed_drain(clock)?;
        Block::new(clock, precise_end, block.frames, tick, rate)
    }
}

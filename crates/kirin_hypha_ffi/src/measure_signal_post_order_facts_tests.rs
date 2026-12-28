// What the test of any order works with beside its list: its dice, and the noise
// of a chain, worked out again from the blocks themselves.
use super::Block;

/// The chain's own noise: the loudest of the last whole quarter second in which
/// the DAW stood still and nothing was muted here, and of what follows it.
#[derive(Default)]
pub(super) struct Floor {
    whole: Option<f32>,
    since: f32,
    frames: u32,
}
impl Floor {
    pub(super) fn hear(&mut self, block: &Block, muted: bool) {
        if muted || block.playing {
            (self.since, self.frames) = (0.0, 0);
            return;
        }
        let peak = if block.peak.is_nan() { 9.0 } else { block.peak };
        self.since = self.since.max(peak);
        self.frames += block.frames;
        if 4 * self.frames >= block.rate {
            self.whole = Some(self.since);
            (self.since, self.frames) = (0.0, 0);
        }
    }
    /// Twice that noise; -100 dBFS without any, or if it is a sound.
    pub(super) fn limit(&self) -> f32 {
        match self.whole.map(|whole| whole.max(self.since)) {
            Some(peak) if peak <= 3.162e-3 => (2.0 * peak).max(1.0e-5),
            _ => 1.0e-5,
        }
    }
}
/// A small generator: the same orders in every run.
pub(super) struct Dice(pub(super) u64);
impl Dice {
    pub(super) fn roll(&mut self, sides: u64) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) % sides
    }
    pub(super) fn of<T: Copy>(&mut self, choices: &[T]) -> T {
        choices[self.roll(choices.len() as u64) as usize]
    }
}

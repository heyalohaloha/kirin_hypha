//! The steady noise a chain makes by itself: hum and hiss of modelled hardware.
//!
//! It is measured at the POST input while the pair is stopped and PRE has not
//! emitted anything, and only sets how low the input has to fall after a test
//! sound before POST may open again. Opening then returns exactly what the user
//! heard before the measurement. One RT writer; atomics only.
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};

/// -100 dBFS: the limit of a chain without noise of its own.
pub const QUIET_PEAK: f32 = 1.0e-5;
/// -50 dBFS. Anything louder is a sound, not a noise floor.
const LOUDEST_NOISE: f32 = 3.162e-3;

#[derive(Debug, Default)]
pub struct ChainNoise {
    now: AtomicU32,
    before: AtomicU32,
    frames: AtomicU32,
    seen: AtomicBool,
}

impl ChainNoise {
    /// One stopped block without any test sound. A quarter of a second is
    /// twelve periods of mains hum.
    pub fn observe(&self, peak: f32, frames: u32, rate: u32) {
        let peak = if peak.is_finite() { peak } else { f32::MAX };
        let now = f32::from_bits(self.now.load(Ordering::Relaxed)).max(peak);
        let frames = self.frames.load(Ordering::Relaxed).saturating_add(frames);
        if rate > 0 && frames >= rate / 4 {
            self.before.store(now.to_bits(), Ordering::Relaxed);
            self.now.store(0, Ordering::Relaxed);
            self.frames.store(0, Ordering::Relaxed);
            self.seen.store(true, Ordering::Release);
        } else {
            self.now.store(now.to_bits(), Ordering::Relaxed);
            self.frames.store(frames, Ordering::Relaxed);
        }
    }

    /// The next block belongs to a test sound: only whole windows before it count.
    pub fn pause(&self) {
        self.now.store(0, Ordering::Relaxed);
        self.frames.store(0, Ordering::Relaxed);
    }

    fn peak(&self) -> Option<f32> {
        self.seen.load(Ordering::Acquire).then(|| {
            let load = |x: &AtomicU32| f32::from_bits(x.load(Ordering::Relaxed));
            load(&self.now).max(load(&self.before))
        })
    }

    /// The chain already sounded, louder than any noise floor, before the test.
    pub fn sounds(&self) -> bool {
        self.peak().is_some_and(|peak| peak > LOUDEST_NOISE)
    }

    /// Twice the measured peak, never below -100 dBFS. None before a whole window.
    pub fn quiet_peak(&self) -> Option<f32> {
        self.peak().map(|peak| {
            if peak <= LOUDEST_NOISE {
                (2.0 * peak).max(QUIET_PEAK)
            } else {
                QUIET_PEAK
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_steady_noise_sets_the_limit_and_a_sound_does_not() {
        let noise = ChainNoise::default();
        assert_eq!(noise.quiet_peak(), None);
        for _ in 0..23 {
            noise.observe(2.0e-4, 512, 48_000);
        }
        assert_eq!(noise.quiet_peak(), None, "not a whole window yet");
        noise.observe(2.0e-4, 512, 48_000);
        assert_eq!(noise.quiet_peak(), Some(4.0e-4));
        assert!(!noise.sounds());
        noise.observe(0.1, 512, 48_000);
        assert_eq!(noise.quiet_peak(), Some(QUIET_PEAK), "a sound is no floor");
        assert!(noise.sounds());
        noise.pause();
        assert_eq!(noise.quiet_peak(), Some(4.0e-4));
        for _ in 0..24 {
            noise.observe(0.0, 512, 48_000);
        }
        assert_eq!(
            noise.quiet_peak(),
            Some(QUIET_PEAK),
            "the noise was turned off"
        );
        noise.observe(f32::NAN, 512, 48_000);
        assert_eq!(noise.quiet_peak(), Some(QUIET_PEAK));
    }
}

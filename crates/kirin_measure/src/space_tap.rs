//! The newest 80 ms of stereo input, kept by the measurement side only while Kirin OS asks to
//! see SPACE, and the contract of the files that carry it. Nothing here runs on the audio
//! thread and nothing here changes a measured value: the tap only copies samples the meter has
//! already accepted.
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, MutexGuard};
use std::time::{Duration, Instant};

/// Written by Kirin OS about once a second while it shows SPACE. Only its age is read.
pub(crate) const ASK_SUFFIX: &str = ".space.ask";
pub(crate) const FILE_SUFFIX: &str = ".space.json";
pub(crate) const WINDOW_MS: u32 = 80;
pub(crate) const MAX_POINTS: usize = 1024;
pub(crate) const MAX_WIRE_BYTES: usize = 3072;
/// Never more than 20 files a second.
pub(crate) const WRITE_PERIOD: Duration = Duration::from_millis(50);
pub(crate) const ASK_CHECK_PERIOD: Duration = Duration::from_millis(200);
pub(crate) const ASK_MAX_AGE: Duration = Duration::from_secs(3);
/// File times are rounded by some file systems.
pub(crate) const ASK_MAX_AHEAD: Duration = Duration::from_secs(2);
pub(crate) const FRAME_MAX_AGE: Duration = Duration::from_millis(250);
/// Measurement drain interval while asked, so the meter hands over 20 times a second.
pub(crate) const MEASURE_WAIT: Duration = WRITE_PERIOD;

#[derive(Default)]
struct Ring {
    pairs: Vec<[f32; 2]>,
    next: usize,
    filled: usize,
    seq: u64,
    at: Option<Instant>,
}

impl Ring {
    fn forget(&mut self) {
        self.next = 0;
        self.filled = 0;
        self.at = None;
    }
}

#[derive(Default)]
pub(crate) struct SpaceTap {
    wanted: AtomicBool,
    ring: Mutex<Ring>,
}

impl SpaceTap {
    fn ring(&self) -> MutexGuard<'_, Ring> {
        self.ring
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    pub(crate) fn wanted(&self) -> bool {
        self.wanted.load(Ordering::Acquire)
    }

    /// Display worker only. Turning it off releases the samples.
    pub(crate) fn set_wanted(&self, wanted: bool) {
        if self.wanted.swap(wanted, Ordering::AcqRel) != wanted {
            let mut ring = self.ring();
            ring.forget();
            if !wanted {
                ring.pairs = Vec::new();
            }
        }
    }

    /// A stop, a gap or a layout without one left/right pair: nothing old may remain.
    pub(crate) fn clear(&self) {
        if self.wanted() {
            self.ring().forget();
        }
    }

    /// `pair` is the left and right channel index of a stereo layout, in `channels`.
    pub(crate) fn push(
        &self,
        interleaved: &[f64],
        channels: usize,
        pair: Option<(usize, usize)>,
        rate: u32,
        now: Instant,
    ) {
        if !self.wanted() {
            return;
        }
        let window = (u64::from(rate) * u64::from(WINDOW_MS) / 1000) as usize;
        let mut ring = self.ring();
        // Read again under the lock: a release must not be followed by a new allocation.
        if !self.wanted() {
            return;
        }
        let Some((left, right)) =
            pair.filter(|(l, r)| window != 0 && *l < channels && *r < channels)
        else {
            return ring.forget();
        };
        if ring.pairs.len() != window {
            ring.pairs = vec![[0.0; 2]; window];
            ring.forget();
        }
        let frames = interleaved.len() / channels;
        for frame in interleaved
            .chunks_exact(channels)
            .skip(frames.saturating_sub(window))
        {
            let at = ring.next;
            ring.pairs[at] = [frame[left] as f32, frame[right] as f32];
            ring.next = (at + 1) % window;
            ring.filled = (ring.filled + 1).min(window);
        }
        if frames != 0 {
            ring.seq = ring.seq.wrapping_add(1);
            ring.at = Some(now);
        }
    }

    /// Number and time of the newest complete window.
    pub(crate) fn newest(&self) -> Option<(u64, Instant)> {
        let ring = self.ring();
        ring.at
            .filter(|_| ring.filled != 0 && ring.filled == ring.pairs.len())
            .map(|at| (ring.seq, at))
    }

    /// Evenly spaced `[left, right]` samples of that window, oldest first.
    pub(crate) fn take(&self, out: &mut [[f32; 2]; MAX_POINTS]) -> Option<(usize, u64, Instant)> {
        let ring = self.ring();
        let window = ring.pairs.len();
        let at = ring.at.filter(|_| window != 0 && ring.filled == window)?;
        let count = window.min(MAX_POINTS);
        for (index, point) in out.iter_mut().take(count).enumerate() {
            *point = ring.pairs[(ring.next + index * window / count) % window];
        }
        Some((count, ring.seq, at))
    }
}

#[cfg(test)]
#[path = "space_tap_tests.rs"]
mod tests;

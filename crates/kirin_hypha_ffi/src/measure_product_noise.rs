//! Clock-aligned, independent PRE/POST quiet evidence. The audio side keeps the
//! last eight complete 100 ms windows (energy, activity bits and samples) in
//! storage made before the callback owns it, and does nothing else. Work on the
//! pair, including whether a background moved, is done only after both
//! callback owners return.
use kirin_measure::{
    measure_probe_gate::{BlockEvidence, ProbeRenderClock, Route, Transport},
    measure_probe_response::QuietFloor,
};

/// Complete windows kept. One more slot holds the one being written.
const KEPT: usize = 8;
const SLOTS: usize = KEPT + 1;

#[derive(Default)]
pub(crate) struct QuietInput {
    next: Option<ProbeRenderClock>,
    rate: u32,
    integrated: u32,
    power: [f64; 2],
    active: [bool; 2],
    nonzero: [[bool; 2]; 8],
    paired: bool,
    complete: usize,
    samples: [[f64; 2]; 8],
    /// `SLOTS` windows of `window` frames each; `head` is the one being written.
    pcm: Vec<[f32; 2]>,
    window: usize,
    head: usize,
}

impl QuietInput {
    /// Make the storage for one admitted rate. Never on the audio thread.
    pub(crate) fn prepared(rate: u32) -> Self {
        let window = rate as usize / 10;
        // Written here, so that no page is first touched by the audio thread.
        let mut pcm = Vec::with_capacity(SLOTS * window);
        pcm.resize(SLOTS * window, [0.; 2]);
        Self {
            pcm,
            window,
            ..Self::default()
        }
    }
    /// Forget what was heard. The storage stays: nothing is freed.
    fn reset(&mut self) {
        let (pcm, window) = (std::mem::take(&mut self.pcm), self.window);
        *self = Self {
            pcm,
            window,
            ..Self::default()
        };
    }
    pub(crate) fn observe_pre<T: Copy + Into<f64>>(
        &mut self,
        channel: Option<&[T]>,
        right: Option<&[T]>,
        facts: BlockEvidence,
        clock: Option<ProbeRenderClock>,
        route: Route,
    ) {
        let Some(x) = channel else {
            self.reset();
            return;
        };
        if facts.route != Some(route)
            || facts.transport != Transport::Stopped
            || facts.recording != Some(false)
            || facts.offline != Some(false)
            || facts.bypass != Some(false)
            || facts.position.is_none()
            || !facts.input_peak.is_some_and(|v| (0.0..1.0e-6).contains(&v))
            || x.len() != facts.frames as usize
            || right.is_some_and(|r| r.len() != x.len())
        {
            self.reset();
            return;
        }
        self.push(
            facts.frames,
            facts.sample_rate,
            clock,
            right.is_some(),
            x.iter()
                .enumerate()
                .map(|(i, &v)| [v.into(), right.map_or(0., |r| r[i].into())]),
        );
    }
    pub(crate) fn observe_post(
        &mut self,
        input: &[f32],
        channels: usize,
        frames: u32,
        rate: u32,
        clock: Option<ProbeRenderClock>,
    ) {
        if !(1..=2).contains(&channels)
            || input.len() != frames as usize * channels
            || input.iter().any(|v| !v.is_finite())
        {
            self.reset();
            return;
        }
        self.push(
            frames,
            rate,
            clock,
            channels == 2,
            input
                .chunks_exact(channels)
                .map(|f| [f64::from(f[0]), f.get(1).copied().map_or(0., f64::from)]),
        );
    }
    fn push(
        &mut self,
        frames: u32,
        rate: u32,
        clock: Option<ProbeRenderClock>,
        paired: bool,
        data: impl Iterator<Item = [f64; 2]>,
    ) {
        let Some(c) = clock else {
            self.reset();
            return;
        };
        let Some(end) = c.end(frames) else {
            self.reset();
            return;
        };
        if c.position < 0 || rate < 8_000 || !rate.is_multiple_of(10) {
            self.reset();
            return;
        }
        if self.next != Some(c) || self.rate != rate || self.paired != paired {
            self.reset();
        }
        self.rate = rate;
        self.paired = paired;
        let n = rate / 10;
        let offset = (c.position % i64::from(n)) as u32;
        let skip = if offset != 0 && self.integrated == 0 {
            n - offset
        } else {
            0
        };
        for sample in data.skip(skip as usize) {
            // The 1e-6 line is for PRE and is applied in `observe_pre`: what
            // the processing adds of its own is the thing to be measured here.
            if sample.iter().any(|x| !x.is_finite()) {
                self.reset();
                return;
            }
            if self.window == n as usize {
                self.pcm[self.head * self.window + self.integrated as usize] =
                    sample.map(|x| x as f32);
            }
            for (i, x) in sample.into_iter().enumerate() {
                // Do not infer exact silence from underflow of squared energy.
                self.active[i] |= x.to_bits() << 1 != 0;
                self.power[i] += x * x;
            }
            self.integrated += 1;
            if self.integrated == n {
                self.nonzero.rotate_right(1);
                self.nonzero[0] = self.active;
                self.active = [false; 2];
                self.samples.rotate_right(1);
                self.samples[0] = self.power;
                self.complete = (self.complete + 1).min(self.samples.len());
                self.head = (self.head + 1) % SLOTS;
                self.integrated = 0;
                self.power = [0.; 2];
            }
        }
        self.next = Some(ProbeRenderClock { position: end, ..c });
    }
    // The first two windows are a guard. All four 100 ms windows (guard
    // included) are entirely zero, or hold one unchanging value, or are nonzero
    // and stable within 1 dB. This excludes measured decay from the preceding
    // trial. Parseval gives RMS over bins of |FFT(x)|/N = sqrt(sum(x²))/N;
    // take the higher observation.
    fn floor(&self, end: i64, n: i64, lane: usize) -> Option<QuietFloor> {
        let shift = self.next?.position.checked_sub(end)?;
        if shift < 0 {
            return None;
        }
        let first = usize::try_from(shift / n).ok()?;
        let windows = self
            .samples
            .get(..self.complete)?
            .get(first..first.checked_add(4)?)?;
        let flags = self
            .nonzero
            .get(..self.complete)?
            .get(first..first.checked_add(4)?)?;
        if flags.iter().all(|row| !row[lane]) && windows.iter().all(|row| row[lane] == 0.) {
            return Some(QuietFloor::VerifiedZero);
        }
        let (mut lo, mut hi) = (f64::INFINITY, 0.0_f64);
        for row in windows {
            let e = row[lane];
            if !e.is_finite() || e <= 0.0 {
                return None;
            }
            lo = lo.min(e);
            hi = hi.max(e);
        }
        // One unchanging value carries no noise: no number is made of what
        // rounding would leave of it.
        let pcm = self.windows(first, n, lane)?;
        let held = pcm[0].first()?.to_bits();
        if pcm.iter().flatten().all(|x| x.to_bits() == held) {
            return Some(QuietFloor::VerifiedZero);
        }
        if 10.0 * (hi / lo).log10() > 1.0 {
            return None;
        }
        // Same normalisation as FFT(x)/RESPONSE_FRAMES. For a stationary
        // background the mean bin power (Parseval) is mean(x²)/FFT_LENGTH.
        // This is broadband power; it is NOT a per-frequency calibration.
        let energy = windows[0][lane].max(windows[1][lane]) / n as f64;
        Some(QuietFloor::Measured(
            (energy / f64::from(kirin_measure::measure_probe_signal::RESPONSE_FRAMES)).sqrt(),
        ))
    }
    /// The samples of four windows, from the `first` most recent complete one
    /// backwards. Off the audio thread.
    fn windows(&self, first: usize, n: i64, lane: usize) -> Option<[Vec<f64>; 4]> {
        if self.window != usize::try_from(n).ok()? || self.pcm.len() != SLOTS * self.window {
            return None;
        }
        Some(std::array::from_fn(|i| {
            let slot = (self.head + SLOTS - 1 - first - i) % SLOTS;
            self.pcm[slot * self.window..(slot + 1) * self.window]
                .iter()
                .map(|f| f64::from(f[lane]))
                .collect()
        }))
    }
    pub(crate) fn pair(
        &self,
        post: &Self,
        first: ProbeRenderClock,
        post_start: i64,
        rate: u32,
    ) -> Option<[QuietFloor; 2]> {
        let a = self.next?;
        let z = post.next?;
        if a != first
            || z != (ProbeRenderClock {
                position: post_start,
                ..first
            })
            || post_start > first.position
            || self.paired != post.paired
            || self.rate != rate
            || post.rate != rate
            || rate < 8_000
            || !rate.is_multiple_of(10)
        {
            return None;
        }
        let n = i64::from(rate / 10);
        // Both channels use exactly [end-4*n,end); no signal, stored
        // at-rest DAC history, assumed silence or post-sweep tail is used.
        let end = post_start.checked_sub(post_start.rem_euclid(n))?;
        if end < 4 * n || first.position.checked_sub(end)? > 3 * n {
            return None;
        }
        let strongest = |s: &Self| -> Option<QuietFloor> {
            let a = s.floor(end, n, 0)?;
            if !s.paired {
                return Some(a);
            }
            match (a, s.floor(end, n, 1)?) {
                (QuietFloor::VerifiedZero, QuietFloor::VerifiedZero) => Some(a),
                (QuietFloor::Measured(x), QuietFloor::Measured(y)) => {
                    Some(QuietFloor::Measured(x.max(y)))
                }
                // A silent lane adds nothing to the one that is heard.
                (QuietFloor::Measured(x), QuietFloor::VerifiedZero)
                | (QuietFloor::VerifiedZero, QuietFloor::Measured(x)) => {
                    Some(QuietFloor::Measured(x))
                }
            }
        };
        Some([strongest(self)?, strongest(post)?])
    }
}

// N1837 synthetic quiet-buffer isolation only. This never enters ProbeGate,
// emits a probe, authenticates a physical receipt, or grants a route.
#[cfg(test)]
mod n1837_song_residual {
    use super::*;
    use kirin_measure::CaptureClockSource;
    fn feed(
        q: &mut QuietInput,
        rate: u32,
        block: u32,
        epoch: u64,
        pos: &mut i64,
        n: u32,
        amp: f32,
    ) {
        let mut left = n;
        while left > 0 {
            let frames = left.min(block);
            let x = vec![amp; frames as usize];
            q.observe_post(
                &x,
                1,
                frames,
                rate,
                Some(ProbeRenderClock {
                    source: CaptureClockSource::StoppedPair,
                    clock_id: 1,
                    epoch,
                    position: *pos,
                }),
            );
            *pos += i64::from(frames);
            left -= frames;
        }
    }
    #[test]
    fn n1837_prior_song_cannot_supply_the_new_quiet_windows() {
        for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
            for block in [32, 512, 2048] {
                let n = rate / 10;
                let mut q = QuietInput::default();
                let mut pos = 0;
                feed(&mut q, rate, block, 1, &mut pos, 4 * n, 0.);
                assert_eq!(
                    q.floor(pos, i64::from(n), 0),
                    Some(QuietFloor::VerifiedZero)
                );
                // Active song energy discards every preceding quiet window.
                feed(&mut q, rate, block, 1, &mut pos, n, 0.1);
                assert!(q.floor(pos, i64::from(n), 0).is_none());
                feed(&mut q, rate, block, 1, &mut pos, 3 * n, 0.);
                assert!(q.floor(pos, i64::from(n), 0).is_none());
                feed(&mut q, rate, block, 1, &mut pos, n, 0.);
                assert_eq!(
                    q.floor(pos, i64::from(n), 0),
                    Some(QuietFloor::VerifiedZero)
                );
                // Even below the input silence threshold a decaying return is not stationary noise.
                for amp in [8e-7, 4e-7, 2e-7, 1e-7] {
                    feed(&mut q, rate, block, 1, &mut pos, n, amp);
                }
                assert!(q.floor(pos, i64::from(n), 0).is_none());
                // New render epoch may never borrow the old four windows.
                feed(&mut q, rate, block, 2, &mut pos, 3 * n, 0.);
                assert!(q.floor(pos, i64::from(n), 0).is_none());
                feed(&mut q, rate, block, 2, &mut pos, n, 0.);
                assert_eq!(
                    q.floor(pos, i64::from(n), 0),
                    Some(QuietFloor::VerifiedZero)
                );
                // Discontinuous clock position discards prior samples as well.
                pos += i64::from(n);
                feed(&mut q, rate, block, 2, &mut pos, 3 * n, 0.);
                assert!(q.floor(pos, i64::from(n), 0).is_none());
            }
        }
    }
}

#[cfg(test)]
#[path = "measure_product_noise_tests.rs"]
mod tests;

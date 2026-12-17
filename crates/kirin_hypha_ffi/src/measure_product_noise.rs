//! Clock-aligned, independent PRE/POST silence evidence. There is no PCM
//! storage. The audio side retains eight complete 100 ms energies with exact activity bits, nothing
//! else. Work on the pair is done only after both callback owners return.
use kirin_measure::{
    measure_probe_gate::{BlockEvidence, ProbeRenderClock, Route, Transport},
    measure_probe_response::QuietFloor,
};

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
}

impl QuietInput {
    pub(crate) fn observe_pre<T: Copy + Into<f64>>(
        &mut self,
        channel: Option<&[T]>,
        right: Option<&[T]>,
        facts: BlockEvidence,
        clock: Option<ProbeRenderClock>,
        route: Route,
    ) {
        let Some(x) = channel else {
            *self = Self::default();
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
            *self = Self::default();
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
            || input.iter().any(|v| !v.is_finite() || v.abs() >= 1.0e-6)
        {
            *self = Self::default();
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
            *self = Self::default();
            return;
        };
        let Some(end) = c.end(frames) else {
            *self = Self::default();
            return;
        };
        if c.position < 0 || rate < 8_000 || !rate.is_multiple_of(10) {
            *self = Self::default();
            return;
        }
        if self.next != Some(c) || self.rate != rate || self.paired != paired {
            *self = Self::default();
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
            if sample.iter().any(|x| !x.is_finite() || x.abs() >= 1.0e-6) {
                *self = Self::default();
                return;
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
                self.integrated = 0;
                self.power = [0.; 2];
            }
        }
        self.next = Some(ProbeRenderClock { position: end, ..c });
    }
    // The first two windows are a guard. Require all four 100 ms windows
    // (guard included) to be entirely zero or nonzero and stable within 1 dB. This
    // excludes measured decay from the preceding trial. Parseval gives RMS
    // over bins of |FFT(x)|/N = sqrt(sum(x²))/N; take the higher observation.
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
                _ => None,
            }
        };
        Some([strongest(self)?, strongest(post)?])
    }
}

//! Clock-aligned, independent PRE/POST silence evidence. There is no PCM
//! storage. The audio side retains eight complete 100 ms energies, nothing
//! else. Work on the pair is done only after both callback owners return.
use kirin_measure::{
    measure_probe_gate::{BlockEvidence, ProbeRenderClock, Route, Transport},
    measure_probe_response::SweepNoiseFloor,
};

#[derive(Default)]
pub(crate) struct QuietInput {
    next: Option<ProbeRenderClock>,
    rate: u32,
    integrated: u32,
    power: f64,
    complete: usize,
    samples: [f64; 8],
}

impl QuietInput {
    pub(crate) fn observe_pre<T: Copy + Into<f64>>(
        &mut self,
        channel: Option<&[T]>,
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
        {
            *self = Self::default();
            return;
        }
        self.push(facts.frames, facts.sample_rate, clock, x.iter().copied().map(Into::into));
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
        self.push(frames, rate, clock, input.chunks_exact(channels).map(|f| f64::from(f[0])));
    }
    fn push(&mut self, frames: u32, rate: u32, clock: Option<ProbeRenderClock>, data: impl Iterator<Item = f64>) {
        let Some(c) = clock else {
            *self = Self::default();
            return;
        };
        let Some(end) = c.end(frames) else {
            *self = Self::default();
            return;
        };
        if c.position < 0 || rate < 8_000 || rate % 10 != 0 {
            *self = Self::default();
            return;
        }
        if self.next != Some(c) || self.rate != rate {
            *self = Self::default();
        }
        self.rate = rate;
        let n = rate / 10;
        let offset = (c.position % i64::from(n)) as u32;
        let skip = if offset != 0 && self.integrated == 0 { n - offset } else { 0 };
        for sample in data.skip(skip as usize) {
            if !sample.is_finite() || sample.abs() >= 1.0e-6 {
                *self = Self::default();
                return;
            }
            self.power += sample * sample;
            self.integrated += 1;
            if self.integrated == n {
                self.samples.rotate_right(1);
                self.samples[0] = self.power;
                self.complete = (self.complete + 1).min(self.samples.len());
                self.integrated = 0;
                self.power = 0.;
            }
        }
        self.next = Some(ProbeRenderClock { position: end, ..c });
    }
    // The first two windows are a guard. Require all four 100 ms windows
    // (guard included) to be nonzero, quiet and stable within 1 dB. This
    // excludes measured decay from the preceding trial. Parseval gives RMS
    // over bins of |FFT(x)|/N = sqrt(sum(x²))/N; take the higher observation.
    fn floor(&self, end: i64, n: i64) -> Option<f64> {
        let shift = self.next?.position.checked_sub(end)?;
        if shift < 0 {
            return None;
        }
        let first = usize::try_from(shift / n).ok()?;
        let windows = self.samples.get(..self.complete)?.get(first..first.checked_add(4)?)?;
        let (mut lo, mut hi) = (f64::INFINITY, 0.0_f64);
        for &e in windows {
            if !e.is_finite() || e <= 0.0 {
                return None;
            }
            lo = lo.min(e);
            hi = hi.max(e);
        }
        if 10.0 * (hi / lo).log10() > 1.0 {
            return None;
        }
        Some(windows[0].max(windows[1]).sqrt() / n as f64)
    }
    pub(crate) fn pair(&self, post: &Self, first: ProbeRenderClock, post_start: i64, rate: u32) -> Option<SweepNoiseFloor> {
        let a = self.next?;
        let z = post.next?;
        if a != first
            || z != (ProbeRenderClock {
                position: post_start,
                ..first
            })
            || post_start > first.position
            || self.rate != rate
            || post.rate != rate
            || rate < 8_000
            || rate % 10 != 0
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
        let q = SweepNoiseFloor {
            source: self.floor(end, n)?,
            capture: post.floor(end, n)?,
        };
        q.is_usable().then_some(q)
    }
}

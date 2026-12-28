//! Deterministic MEASURE source tables, constructed off the audio thread.
//! This module has no host, sender, playback, FFI or runtime integration.
use sha2::{Digest, Sha256};
use std::f64::consts::{PI, TAU};

pub const SYNC_FRAMES: u32 = 1 << 12;
pub const RESPONSE_FRAMES: u32 = 1 << 17;
pub(crate) const RESPONSE_SWEEP_START_HZ: f64 = 10.0;
pub(crate) const RESPONSE_SWEEP_RATE_FRACTION: f64 = 0.45;
const MAX_RATE: u32 = 384_000;
const MAX_SECONDS: u32 = 8;
const MAX_STEPS: usize = 128;

pub(crate) fn max_body_frames(rate_hz: u32) -> u32 {
    (rate_hz.saturating_mul(MAX_SECONDS)).max(RESPONSE_FRAMES)
}

/// 表の後ろに続けて捕る長さ（整定と遅れの分、秒）。
pub const CAPTURE_SETTLE_SECONDS: u32 = 2;

/// 8 秒の上限に入る目的の、捕る長さの上限（先頭の同期の分を含む）。
pub fn general_capture_limit(rate_hz: u32) -> Option<u32> {
    (8_000..=MAX_RATE)
        .contains(&rate_hz)
        .then(|| max_body_frames(rate_hz) + SYNC_FRAMES)
}

/// 折り返し（Alias）の並びの捕る長さの上限。定数ではなく、並びの長さ
/// （余白を含む 16 音）と整定の分から出す。
pub fn fold_capture_limit(rate_hz: u32) -> Option<u32> {
    let table = program::fold_margin::dwell_frames(rate_hz)? * program::fold_margin::DWELLS;
    u32::try_from(table)
        .ok()?
        .checked_add(rate_hz.checked_mul(CAPTURE_SETTLE_SECONDS)?)?
        .checked_add(SYNC_FRAMES)
}

/// Bound a detached capture by the longest capture any fixed plan makes.
/// This is not admission; each plan keeps its own limit.
pub fn max_capture_frames(rate_hz: u32) -> Option<u32> {
    Some(general_capture_limit(rate_hz)?.max(fold_capture_limit(rate_hz)?))
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LevelStep {
    pub frames: u32,
    pub peak_dbfs: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Probe<'a> {
    Sine {
        hz: f64,
        frames: u32,
        peak_dbfs: f64,
    },
    Steps {
        hz: f64,
        steps: &'a [LevelStep],
    },
    Sweep {
        peak_dbfs: f64,
    },
    Pink {
        frames: u32,
        peak_dbfs: f64,
    },
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ProbePlan<'a> {
    pub rate_hz: u32,
    pub seed: u64,
    pub sync_peak_dbfs: Option<f64>,
    pub probe: Probe<'a>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ProbeError {
    InvalidRate,
    InvalidFrequency,
    InvalidFrames,
    InvalidLevel,
    EmptyWave,
}

#[derive(Debug)]
pub struct ProbeTable {
    samples: Box<[f32]>,
    right: Option<Box<[f32]>>,
    sync_frames: usize,
    rate_hz: u32,
}

impl ProbeTable {
    /// Safety-stage chirp only. No measurement body. The caller checks the
    /// actual stage, routing and output permit; a table is never permission.
    pub fn safety_mark_offline(rate_hz: u32, peak_cdbfs: i16) -> Result<Self, ProbeError> {
        if !(8_000..=MAX_RATE).contains(&rate_hz) {
            return Err(ProbeError::InvalidRate);
        }
        if !rate_hz.is_multiple_of(5) {
            return Err(ProbeError::InvalidFrames);
        }
        if !(-12_000..=0).contains(&peak_cdbfs) {
            return Err(ProbeError::InvalidLevel);
        }
        let sync_frames = (rate_hz / 5) as usize;
        let mut samples = vec![0.0; sync_frames].into_boxed_slice();
        let high = f64::from(rate_hz) * RESPONSE_SWEEP_RATE_FRACTION;
        chirp(&mut samples, rate_hz, 100.0, high, 0.005);
        set_peak(&mut samples, f64::from(peak_cdbfs) / 100.0)?;
        Ok(Self {
            samples,
            right: None,
            sync_frames,
            rate_hz,
        })
    }

    pub fn samples(&self) -> &[f32] {
        &self.samples
    }

    /// None denotes a legacy mono table copied to each admitted lane.
    pub fn right_samples(&self) -> Option<&[f32]> {
        self.right.as_deref()
    }

    /// Non-RT proof of the exact f32 program and its clock/layout parameters.
    /// This says nothing about whether a callback wrote or received it.
    pub fn program_digest(&self) -> [u8; 32] {
        let mut hash = Sha256::new();
        hash.update(self.rate_hz.to_le_bytes());
        hash.update((self.sync_frames as u64).to_le_bytes());
        hash.update((self.samples.len() as u64).to_le_bytes());
        for sample in self.samples.as_ref() {
            hash.update(sample.to_le_bytes());
        }
        if let Some(right) = self.right_samples() {
            hash.update(b"hypha:stereo:v1");
            for sample in right {
                hash.update(sample.to_le_bytes());
            }
        }
        hash.finalize().into()
    }

    /// Non-RT: preserve the exact deterministic shape and synchronization
    /// prefix while taking it down for a safety stage. Never amplify.
    pub fn attenuated_offline(&self, from_cdbfs: i16, to_cdbfs: i16) -> Option<Self> {
        if !(-12_000..=0).contains(&to_cdbfs) || !(to_cdbfs..=0).contains(&from_cdbfs) {
            return None;
        }
        let gain = 10.0_f64.powf(f64::from(to_cdbfs - from_cdbfs) / 2000.0);
        let cap = 10.0_f64.powf(f64::from(to_cdbfs) / 2000.0) as f32;
        Some(Self {
            samples: self
                .samples
                .iter()
                .map(|sample| ((f64::from(*sample) * gain) as f32).clamp(-cap, cap))
                .collect(),
            right: self.right_samples().map(|lane| {
                lane.iter()
                    .map(|sample| ((f64::from(*sample) * gain) as f32).clamp(-cap, cap))
                    .collect()
            }),
            sync_frames: self.sync_frames,
            rate_hz: self.rate_hz,
        })
    }

    pub fn rate_hz(&self) -> u32 {
        self.rate_hz
    }

    pub fn sync_frames(&self) -> usize {
        self.sync_frames
    }
}

impl ProbePlan<'_> {
    /// Allocates the complete table. Call only from the non-realtime owner.
    /// All plan levels are digital sample peaks, not RMS, LUFS or true peak.
    pub fn build_offline(self) -> Result<ProbeTable, ProbeError> {
        if !(8_000..=MAX_RATE).contains(&self.rate_hz) {
            return Err(ProbeError::InvalidRate);
        }
        let fmax = self.rate_hz as f64 * RESPONSE_SWEEP_RATE_FRACTION;
        let max_frames = max_body_frames(self.rate_hz);
        let frames_ok = |frames| (2..=max_frames).contains(&frames);
        let frequency = |hz: f64| {
            if hz.is_finite() && hz > 0.0 && hz <= fmax {
                Ok(())
            } else {
                Err(ProbeError::InvalidFrequency)
            }
        };
        // Validate the complete plan before allocating or emitting any table.
        let sync_frames = if let Some(db) = self.sync_peak_dbfs {
            amplitude(db)?;
            SYNC_FRAMES
        } else {
            0
        };
        let body_frames = match self.probe {
            Probe::Sweep { peak_dbfs } => {
                amplitude(peak_dbfs)?;
                RESPONSE_FRAMES
            }
            Probe::Sine {
                hz,
                frames,
                peak_dbfs,
            } => {
                frequency(hz)?;
                amplitude(peak_dbfs)?;
                frames
            }
            Probe::Steps { hz, steps } => {
                frequency(hz)?;
                if steps.len() > MAX_STEPS {
                    return Err(ProbeError::InvalidFrames);
                }
                steps.iter().try_fold(0u32, |total, step| {
                    amplitude(step.peak_dbfs)?;
                    if !frames_ok(step.frames) {
                        return Err(ProbeError::InvalidFrames);
                    }
                    total
                        .checked_add(step.frames)
                        .ok_or(ProbeError::InvalidFrames)
                })?
            }
            Probe::Pink { frames, peak_dbfs } => {
                amplitude(peak_dbfs)?;
                frames
            }
        };
        if !frames_ok(body_frames) {
            return Err(ProbeError::InvalidFrames);
        }
        let mut samples = vec![0.0; (sync_frames + body_frames) as usize];
        let (sync, body) = samples.split_at_mut(sync_frames as usize);
        if let Some(db) = self.sync_peak_dbfs {
            chirp(sync, self.rate_hz, 100.0, fmax, 0.005);
            set_peak(sync, db)?;
        }
        match self.probe {
            Probe::Sweep { peak_dbfs } => {
                chirp(body, self.rate_hz, RESPONSE_SWEEP_START_HZ, fmax, 0.010);
                set_peak(body, peak_dbfs)?;
            }
            Probe::Sine { hz, peak_dbfs, .. } => {
                sine(body, 0, self.rate_hz, hz);
                set_peak(body, peak_dbfs)?;
            }
            Probe::Steps { hz, steps } => {
                let mut start = 0;
                for step in steps {
                    let end = start + step.frames as usize;
                    let segment = &mut body[start..end];
                    sine(segment, start, self.rate_hz, hz);
                    set_peak(segment, step.peak_dbfs)?;
                    start = end;
                }
            }
            Probe::Pink { peak_dbfs, .. } => {
                pink(body, self.seed);
                set_peak(body, peak_dbfs)?;
            }
        }
        Ok(ProbeTable {
            samples: samples.into_boxed_slice(),
            right: None,
            sync_frames: sync_frames as usize,
            rate_hz: self.rate_hz,
        })
    }
}

fn amplitude(db: f64) -> Result<f64, ProbeError> {
    if !(-120.0..=0.0).contains(&db) {
        return Err(ProbeError::InvalidLevel);
    }
    Ok(10.0f64.powf(db / 20.0))
}

fn set_peak(samples: &mut [f32], db: f64) -> Result<(), ProbeError> {
    let peak = samples
        .iter()
        .map(|sample| sample.abs() as f64)
        .fold(0.0, f64::max);
    if peak <= 0.0 || !peak.is_finite() {
        return Err(ProbeError::EmptyWave);
    }
    let gain = amplitude(db)? / peak;
    for sample in samples {
        *sample = (*sample as f64 * gain) as f32;
    }
    Ok(())
}

fn sine(samples: &mut [f32], start: usize, rate: u32, hz: f64) {
    for (i, sample) in samples.iter_mut().enumerate() {
        *sample = (TAU * (start + i) as f64 * hz / rate as f64).sin() as f32;
    }
}

fn chirp(samples: &mut [f32], rate: u32, low: f64, high: f64, fade_seconds: f64) {
    let last = samples.len() - 1;
    let k = (high / low).ln() * rate as f64 / last as f64;
    let fade_frames = (fade_seconds * rate as f64).min(last as f64 / 2.0);
    for (i, sample) in samples.iter_mut().enumerate() {
        let t = i as f64 / rate as f64;
        let phase = TAU * low * (k * t).exp_m1() / k;
        let edge = i.min(last - i) as f64;
        let window = (1.0 - (PI * (edge / fade_frames).min(1.0)).cos()) / 2.0;
        *sample = (phase.sin() * window) as f32;
    }
}

// Fixed SplitMix64 and Voss-McCartney octave rows. Seeds are portable; matching
// PRE/POST must also use the same plan and engine version. No ambient RNG.
fn random_signed(state: &mut u64) -> f64 {
    *state = state.wrapping_add(0x9E37_79B9_7F4A_7C15);
    let mut z = *state;
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    let bits = (z ^ (z >> 31)) >> 40;
    (bits as f64 / 8_388_608.0) - 1.0
}

fn pink(samples: &mut [f32], mut seed: u64) {
    let mut rows = std::array::from_fn::<_, 16, _>(|_| random_signed(&mut seed));
    let mut sum: f64 = rows.iter().sum();
    for (i, sample) in samples.iter_mut().enumerate() {
        let row = (i + 1).trailing_zeros().min((rows.len() - 1) as u32) as usize;
        let next = random_signed(&mut seed);
        sum += next - rows[row];
        rows[row] = next;
        *sample = (sum + random_signed(&mut seed)) as f32;
    }
}

#[cfg(test)]
mod tests;

#[path = "measure_stimulus_program.rs"]
pub mod program;

#[cfg(test)]
#[path = "measure_tone_truth_tests.rs"]
mod tone_truth;

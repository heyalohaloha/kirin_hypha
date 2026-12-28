//! Test paths with known answers, applied to the exact f32 program that is played.
use std::f64::consts::TAU;

/// Paths that add no distortion: every distortion reading on them must be a limit.
#[derive(Clone, Copy, Debug)]
pub(crate) enum Clean {
    Nothing,
    Gain,
    Delay,
    Dither,
    Hum,
}
pub(crate) const DELAY_FRAMES: usize = 137;

/// The returned audio and the lag the synchronization mark would report.
pub(crate) struct Returned {
    pub samples: Vec<f32>,
    pub lag: usize,
}

impl Clean {
    pub(crate) fn apply(self, sent: &[f32], rate: u32, seed: u64) -> Returned {
        let fs = f64::from(rate);
        // The capture goes on for a while after the program ends.
        let mut x = sent.to_vec();
        x.resize(sent.len() + rate as usize / 2, 0.0);
        let mut lag = 0;
        let samples = match self {
            Self::Nothing => x,
            Self::Gain => x.iter().map(|v| v * 0.794_328_2).collect(),
            Self::Delay => {
                lag = DELAY_FRAMES;
                std::iter::repeat_n(0.0, DELAY_FRAMES)
                    .chain(x.iter().copied())
                    .collect()
            }
            Self::Dither => {
                let mut state = seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1;
                let mut unit = move || {
                    state ^= state << 13;
                    state ^= state >> 7;
                    state ^= state << 17;
                    (state >> 11) as f64 / (1u64 << 53) as f64
                };
                x.iter()
                    .map(|&v| {
                        let q = f64::from(v) * 32768.0 + unit() - unit();
                        (q.round() / 32768.0) as f32
                    })
                    .collect()
            }
            Self::Hum => {
                // Mains and its harmonics, a different phase on every take.
                let phase = seed as f64 * 1.7;
                (0..x.len())
                    .map(|n| {
                        let t = n as f64 / fs;
                        let hum: f64 = (1..=40)
                            .map(|h| {
                                let a = 1e-3 / f64::from(h * h);
                                a * (TAU * 50.0 * f64::from(h) * t + phase * f64::from(h)).sin()
                            })
                            .sum();
                        x[n] + hum as f32
                    })
                    .collect()
            }
        };
        Returned { samples, lag }
    }
}

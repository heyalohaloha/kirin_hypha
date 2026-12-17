//! U26: measured 2×2 transfer, using two independent phase-coherent captures.
use super::harmonics::{InvalidCapture, Level};
use super::intermodulation::supported_capture;
use rustfft::num_complex::Complex;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Basis {
    LeftRight,
    MidSide,
}

pub struct Capture<'a> {
    /// Measured PRE on the stimulated axis (L, R, M, or S).
    pub pre: &'a [f64],
    pub post_left: &'a [f64],
    pub post_right: &'a [f64],
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Transfer {
    pub gain_db: Level,
    pub phase_deg: Option<f64>,
}
#[derive(Debug, Clone, PartialEq)]
pub struct StereoPoint {
    pub hz: f64,
    /// matrix[output_axis][input_axis]. Phase is relative to the given PRE.
    pub matrix: [[Transfer; 2]; 2],
    /// Leakage relative to the same source's intended output, not full-scale.
    pub leakage_db: [Option<Level>; 2],
    pub diagonal_gain_delta_db: Option<f64>,
    pub diagonal_phase_delta_deg: Option<f64>,
}

/// Coherent periodic dwell, or a calibrated already-aligned capture section
/// at a requested coherent bin. No internal time alignment or claim of LTI.
pub fn measure_stereo_point(
    basis: Basis,
    captures: [Capture<'_>; 2],
    fs: f64,
    bin: usize,
) -> Result<StereoPoint, InvalidCapture> {
    let n = captures[0].pre.len();
    if !(8_000.0..=384_000.0).contains(&fs) {
        return Err(InvalidCapture::SampleRate);
    }
    if bin == 0 || bin >= n.div_ceil(2) {
        return Err(InvalidCapture::FundamentalOutsideBand);
    }
    let mut h = [[Complex::new(0.0, 0.0); 2]; 2];
    let step = -std::f64::consts::TAU * bin as f64 / n as f64;
    let coeff = |x: &[f64]| {
        x.iter()
            .enumerate()
            .fold(Complex::new(0.0, 0.0), |a, (i, &x)| {
                let (s, c) = (step * i as f64).sin_cos();
                a + Complex::new(x * c, x * s)
            })
            * (2.0 / n as f64)
    };
    for (axis, c) in captures.into_iter().enumerate() {
        if [c.pre, c.post_left, c.post_right]
            .into_iter()
            .any(|s| s.len() != n || !supported_capture(s))
        {
            return Err(InvalidCapture::Shape);
        }
        let x = coeff(c.pre);
        let fit_power = x.norm_sqr() * 0.5;
        // Check coherence by direct residual (without subtracting nearly equal powers).
        let error = c
            .pre
            .iter()
            .enumerate()
            .map(|(i, &s)| {
                let (sine, cosine) = (step * i as f64).sin_cos();
                let residual = s - x.re * cosine - x.im * sine;
                residual * residual
            })
            .sum::<f64>()
            / n as f64;
        if fit_power <= 1e-30 || error > 1e-8 * fit_power {
            return Err(InvalidCapture::IncoherentPre);
        }
        let l = coeff(c.post_left) / x;
        let r = coeff(c.post_right) / x;
        let (a, b) = match basis {
            Basis::LeftRight => (l, r),
            Basis::MidSide => ((l + r) * 0.5, (l - r) * 0.5),
        };
        h[0][axis] = a;
        h[1][axis] = b;
    }
    let floor = 1e-14;
    let value = |a: Complex<f64>| {
        if a.norm() <= floor {
            Transfer {
                gain_db: Level::BelowFloor,
                phase_deg: None,
            }
        } else {
            Transfer {
                gain_db: Level::ObservedDb(20.0 * a.norm().log10()),
                phase_deg: Some(a.arg().to_degrees()),
            }
        }
    };
    let leakage = |source: usize| {
        let a = h[source][source].norm();
        let b = h[1 - source][source].norm();
        if a <= floor {
            None
        } else if b <= floor {
            Some(Level::BelowFloor)
        } else {
            Some(Level::ObservedDb(20.0 * (b / a).log10()))
        }
    };
    let matrix = h.map(|row| row.map(value));
    let (gain, phase) = match (matrix[0][0].gain_db, matrix[1][1].gain_db) {
        (Level::ObservedDb(a), Level::ObservedDb(b)) => {
            (Some(b - a), Some((h[1][1] / h[0][0]).arg().to_degrees()))
        }
        _ => (None, None),
    };
    Ok(StereoPoint {
        hz: bin as f64 * fs / n as f64,
        matrix,
        leakage_db: [leakage(0), leakage(1)],
        diagonal_gain_delta_db: gain,
        diagonal_phase_delta_deg: phase,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    const N: usize = 1024;
    const K: usize = 32;
    fn tone(g: f64, phase: f64) -> [f64; N] {
        std::array::from_fn(|i| {
            g * (std::f64::consts::TAU * K as f64 * i as f64 / N as f64 + phase).sin()
        })
    }
    fn db(a: Level, want: f64) {
        assert!(matches!(a,Level::ObservedDb(v) if (v-want).abs()<0.01));
    }
    #[test]
    fn stereo_matrix_and_phase_have_direction() {
        let input = tone(0.5, 0.0);
        let (al, ar) = (tone(0.5, 0.0), tone(0.005, 0.0));
        let a = Capture {
            pre: &input,
            post_left: &al,
            post_right: &ar,
        };
        let (bl, br) = (tone(0.04, 0.0), tone(0.25, 0.4));
        let b = Capture {
            pre: &input,
            post_left: &bl,
            post_right: &br,
        };
        let r = measure_stereo_point(Basis::LeftRight, [a, b], 48_000.0, K).unwrap();
        db(r.leakage_db[0].unwrap(), -40.0);
        db(
            Level::ObservedDb(r.diagonal_gain_delta_db.unwrap()),
            20.0 * 0.5_f64.log10(),
        );
        assert!((r.diagonal_phase_delta_deg.unwrap() - 0.4_f64.to_degrees()).abs() < 0.1);
    }
    #[test]
    fn mid_side_uses_independent_even_and_odd_probes() {
        let input = tone(0.5, 0.0);
        let both = tone(0.75, 0.0);
        let mid = Capture {
            pre: &input,
            post_left: &both,
            post_right: &both,
        };
        let (sl, sr) = (tone(0.25, 0.0), tone(-0.25, 0.0));
        let side = Capture {
            pre: &input,
            post_left: &sl,
            post_right: &sr,
        };
        let m = measure_stereo_point(Basis::MidSide, [mid, side], 48_000.0, K).unwrap();
        db(m.matrix[0][0].gain_db, 20.0 * 1.5_f64.log10());
        db(m.matrix[1][1].gain_db, 20.0 * 0.5_f64.log10());
        assert_eq!(m.leakage_db, [Some(Level::BelowFloor); 2]);
    }

    #[test]
    fn unity_loopback_repeats_without_reporting_leakage_or_its_phase() {
        let silence = [0.0; N];
        // Run the unchanged transfer at three independent stimulus phases.
        for phase in [0.0, 0.6, -1.3] {
            let input = tone(0.5, phase);
            for basis in [Basis::LeftRight, Basis::MidSide] {
                let inverted = input.map(|sample| -sample);
                let a = Capture {
                    pre: &input,
                    post_left: &input,
                    post_right: if basis == Basis::MidSide {
                        &input
                    } else {
                        &silence
                    },
                };
                let b = Capture {
                    pre: &input,
                    post_left: if basis == Basis::MidSide {
                        &input
                    } else {
                        &silence
                    },
                    post_right: if basis == Basis::MidSide {
                        &inverted
                    } else {
                        &input
                    },
                };
                let point = measure_stereo_point(basis, [a, b], 48_000.0, K).unwrap();
                assert_eq!(point.leakage_db, [Some(Level::BelowFloor); 2]);
                for axis in 0..2 {
                    db(point.matrix[axis][axis].gain_db, 0.0);
                    assert!(point.matrix[axis][axis].phase_deg.unwrap().abs() < 1e-10);
                    let off_diagonal = point.matrix[1 - axis][axis];
                    assert_eq!(off_diagonal.gain_db, Level::BelowFloor);
                    assert_eq!(off_diagonal.phase_deg, None);
                }
            }
        }
    }
}

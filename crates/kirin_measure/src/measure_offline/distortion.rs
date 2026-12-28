//! What part of a returned line can be called distortion. The tone that was sent
//! carries faint lines of its own, and a capture has a smallest line it can
//! resolve. A line is distortion only when it is clearly above both; otherwise
//! only an upper limit is known, and no value is given.
use super::harmonics::Level;

/// One rounding step of the 32-bit samples that carry the tone and its return,
/// relative to the reference tone (about -132 dB).
pub(super) const CAPTURE_RATIO: f64 = 1.0 / 4_194_304.0;

/// Neighbouring bins on each side that describe the broadband noise at a line.
const NEIGHBOURS: usize = 128;
/// A line must carry this many times the mean noise power around it. Noise
/// alone reaches that about once in ten million bins.
const NOISE_POWER_RATIO: f64 = 16.0;
const SPILL_RATIO: f64 = 8.0;
const MAINS_HZ: [f64; 2] = [50.0, 60.0];

/// The amplitude below which `bin` cannot be told from noise or mains hum.
/// `spectrum` holds the returned amplitudes; `lines` are the carriers and the
/// places where distortion is looked for, which say nothing about the noise.
pub(super) fn resolution(spectrum: &[f64], bin_hz: f64, bin: usize, lines: &[usize]) -> f64 {
    let beside_line = |k: usize| lines.iter().any(|&line| line.abs_diff(k) <= 2);
    let first = bin.saturating_sub(NEIGHBOURS).max(1);
    let last = (bin + NEIGHBOURS).min(spectrum.len().saturating_sub(1));
    let mut around: Vec<f64> = (first..=last)
        .filter(|&k| !beside_line(k))
        .map(|k| spectrum[k] * spectrum[k])
        .collect();
    let noise = if around.is_empty() {
        0.0
    } else {
        let middle = around.len() / 2;
        let median = *around.select_nth_unstable_by(middle, f64::total_cmp).1;
        // The power of noise is spread exponentially: mean = median / ln 2.
        (NOISE_POWER_RATIO * median / std::f64::consts::LN_2).sqrt()
    };
    noise
        .max(hum(spectrum, bin_hz, bin, lines))
        .max(spill(spectrum, bin, lines, noise))
}

/// A line locked to the tone sits in one bin. Energy in the bins right beside it
/// comes from something that is not locked (hum between two bins, a drifting
/// tone); the line must then stand far above that.
fn spill(spectrum: &[f64], bin: usize, lines: &[usize], noise: f64) -> f64 {
    let beside = (bin.saturating_sub(2).max(1)..=bin + 2)
        .filter(|&k| k != bin && k < spectrum.len() && !lines.contains(&k))
        .map(|k| spectrum[k])
        .fold(0.0_f64, f64::max);
    if beside > noise {
        SPILL_RATIO * beside
    } else {
        0.0
    }
}

/// A line on a mains harmonic is not distinguishable from hum when the other
/// mains harmonics beside it are about as strong.
fn hum(spectrum: &[f64], bin_hz: f64, bin: usize, lines: &[usize]) -> f64 {
    let hz = bin as f64 * bin_hz;
    let mut floor = 0.0_f64;
    for mains in MAINS_HZ {
        let order = (hz / mains).round();
        // Mains drifts a little, and more so at its higher harmonics.
        let near = (bin_hz + 0.002 * hz).min(3.0 * bin_hz);
        if order < 1.0 || (hz - order * mains).abs() > near {
            continue;
        }
        for step in [-2.0, -1.0, 1.0, 2.0] {
            if order + step < 1.0 {
                continue;
            }
            let at = ((order + step) * mains / bin_hz).round() as usize;
            for k in at.saturating_sub(1)..=at + 1 {
                if k < spectrum.len() && !lines.contains(&k) {
                    floor = floor.max(2.0 * spectrum[k]);
                }
            }
        }
    }
    floor
}

/// One place where distortion is looked for, as ratios to the reference tone.
#[derive(Debug, Clone, Copy)]
pub(super) struct Line {
    pub returned: f64,
    pub sent: f64,
    pub floor: f64,
}

impl Line {
    pub(super) fn detected(&self) -> bool {
        self.returned > 2.0 * self.sent + self.floor
    }
    /// The most distortion that can be hiding in this line.
    fn ceiling(&self) -> f64 {
        self.returned + self.sent
    }
}

/// How the lines of one reading are added up.
#[derive(Debug, Clone, Copy)]
pub(super) enum Sum {
    Power,
    Amplitude,
}

/// The reading, and the limit when nothing was found.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(super) struct Verdict {
    pub level: Level,
    pub limit_db: Option<f64>,
}

impl Sum {
    fn of(self, values: impl Iterator<Item = f64>) -> f64 {
        match self {
            Sum::Power => values.map(|v| v * v).sum::<f64>().sqrt(),
            Sum::Amplitude => values.sum(),
        }
    }
}

/// Add the lines that are distortion. With none, report how much could be hiding.
pub(super) fn verdict(lines: &[Line], sum: Sum) -> Verdict {
    if lines.iter().any(Line::detected) {
        let found = sum.of(lines.iter().filter(|l| l.detected()).map(|l| l.returned));
        return Verdict {
            level: Level::ObservedDb(20.0 * found.log10()),
            limit_db: None,
        };
    }
    let floor = lines.iter().fold(0.0_f64, |m, l| m.max(l.floor));
    let limit = sum.of(lines.iter().map(Line::ceiling)).max(floor);
    Verdict {
        level: Level::BelowFloor,
        limit_db: (limit > 0.0).then(|| 20.0 * limit.log10()),
    }
}

#[cfg(test)]
mod n1861_independent_floor {
    use super::*;
    #[test]
    fn float32_floor_and_contamination_have_strict_boundaries() {
        // Analytic comparison: q=2^-22, the fixed conservative capture guard,
        // not a claim that -132.45 dBc is universally measurable.
        let q = 2_f64.powi(-22);
        assert_eq!(q, CAPTURE_RATIO);
        for sent in [0.0, q, 10. * q] {
            for floor in [q, 4. * q, 100. * q] {
                let threshold = 2. * sent + floor;
                let below = f64::from_bits(threshold.to_bits() - 1);
                let above = f64::from_bits(threshold.to_bits() + 1);
                for returned in [below, threshold] {
                    let v = verdict(
                        &[Line {
                            returned,
                            sent,
                            floor,
                        }],
                        Sum::Power,
                    );
                    assert_eq!(v.level, Level::BelowFloor);
                    assert!(v.limit_db.is_some());
                }
                let v = verdict(
                    &[Line {
                        returned: above,
                        sent,
                        floor,
                    }],
                    Sum::Power,
                );
                match v.level {
                    Level::ObservedDb(db) => assert!((db - 20. * above.log10()).abs() < 1e-10),
                    _ => panic!("qualified deterministic line was unread"),
                }
            }
        }
    }
}

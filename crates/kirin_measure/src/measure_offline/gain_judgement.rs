//! The three takes of a level point, each judged by the windows at its end.
//! One take that has not come to rest keeps the point from being one number.

use super::gain_windows::{read_gain_windows, windows_fit, GainWindows};
use super::harmonics::{repeatability, Level, Repeatability};
use super::level_frequency::GridPoint;
use super::settle::Settling;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Unrested {
    /// The level was still coming to rest. The gain holds the range.
    StillSettling,
    /// Noise keeps the takes from one value. A qualified <=1 dB uncertainty
    /// band is not a scalar, and must keep the Noise reason.
    Noise,
    /// The take does not hold the windows a gain is read from. No number and
    /// no range.
    TooShort,
}

/// Replace the gain of `point` by what the last windows of the takes say. Takes
/// too short for the independent margins cannot publish the whole-tone mean.
/// They say so apart from every other missing gain.
pub fn judge_gain(point: &mut GridPoint, pre: [&[f64]; 3], post: [&[f64]; 3], rate: f64) {
    if pre
        .iter()
        .any(|take| windows_fit(take.len(), rate, point.hz) == Some(false))
    {
        point.gain = Repeatability::NotMeasured;
        point.unrested = Some(Unrested::TooShort);
        return;
    }
    let read = [0, 1, 2]
        .map(|i| read_gain_windows(pre[i], post[i], Some(post[(i + 1) % 3]), rate, point.hz));
    if let [Some(a), Some(b), Some(c)] = read {
        (point.gain, point.unrested) = combine_with_noise([a, b, c]);
    } else {
        point.gain = Repeatability::NotMeasured;
        point.unrested = None;
    }
}

fn combine_with_noise(takes: [GainWindows; 3]) -> (Repeatability, Option<Unrested>) {
    let states = takes.each_ref().map(|take| take.settling);
    // Exact repeated noise-free captures and every previously supported
    // scalar stay bit-for-bit on the old rule.
    if takes.iter().all(|t| t.noise_range.sigma == 0.0)
        || states.iter().all(|s| matches!(s, Settling::Single(_)))
        || states.iter().all(|s| !matches!(s, Settling::Noise { .. }))
    {
        return combine(states);
    }

    let settling = states
        .iter()
        .any(|s| matches!(s, Settling::Settling { .. }));
    let moving = states.iter().any(|s| matches!(s, Settling::Moving { .. }));
    let (mut low, mut high) = (f64::INFINITY, f64::NEG_INFINITY);
    for take in &takes {
        let (a, b) = take.noise_range.bounds();
        low = low.min(a);
        high = high.max(b);
        let (a, b) = match take.settling {
            Settling::Single(v) => (v, v),
            Settling::Settling { low, high }
            | Settling::Moving { low, high }
            | Settling::Noise { low, high } => (low, high),
        };
        low = low.min(a);
        high = high.max(b);
    }
    let range = Repeatability::Varying {
        min_db: low,
        max_db: high,
    };
    if settling {
        // The largest observed and extrapolated band takes precedence.
        return (range, Some(Unrested::StillSettling));
    }
    if moving {
        // A moving range is what the last measured windows actually saw,
        // not an estimate of an extrapolated or complete modulation cycle.
        let low = takes
            .iter()
            .map(|t| t.noise_range.observed_low)
            .fold(f64::INFINITY, f64::min);
        let high = takes
            .iter()
            .map(|t| t.noise_range.observed_high)
            .fold(f64::NEG_INFINITY, f64::max);
        return (
            Repeatability::Varying {
                min_db: low,
                max_db: high,
            },
            None,
        );
    }
    if low.is_finite() && high.is_finite() && high > low && high - low <= 1.0 {
        (range, Some(Unrested::Noise))
    } else {
        (Repeatability::NotMeasured, Some(Unrested::Noise))
    }
}

fn combine(takes: [Settling; 3]) -> (Repeatability, Option<Unrested>) {
    let (mut low, mut high) = (f64::INFINITY, f64::NEG_INFINITY);
    let (mut settling, mut moving, mut noise) = (false, false, false);
    for take in takes {
        let (a, b) = match take {
            Settling::Single(v) => (v, v),
            Settling::Settling { low, high } => {
                settling = true;
                (low, high)
            }
            Settling::Moving { low, high } => {
                moving = true;
                (low, high)
            }
            Settling::Noise { low, high } => {
                noise = true;
                (low, high)
            }
        };
        (low, high) = (low.min(a), high.max(b));
    }
    let varying = Repeatability::Varying {
        min_db: low,
        max_db: high,
    };
    if noise {
        return (Repeatability::NotMeasured, Some(Unrested::Noise));
    }
    if settling {
        return (varying, Some(Unrested::StillSettling));
    }
    if moving {
        return (varying, None);
    }
    let values = takes.map(|take| match take {
        Settling::Single(v) => Some(Level::ObservedDb(v)),
        _ => None,
    });
    (repeatability(values), None)
}

#[cfg(test)]
#[path = "gain_short_tests.rs"]
mod short_tests;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn one_take_that_has_not_rested_keeps_the_point_from_one_number() {
        let single = Settling::Single(1.0);
        let settling = Settling::Settling {
            low: 0.9,
            high: 1.3,
        };
        let noise = Settling::Noise {
            low: 0.0,
            high: 2.0,
        };
        let moving = Settling::Moving {
            low: 0.8,
            high: 1.2,
        };
        let range = |a, b| Repeatability::Varying {
            min_db: a,
            max_db: b,
        };
        assert!(matches!(
            combine([single; 3]),
            (Repeatability::Measured { db, .. }, None) if db == 1.0
        ));
        assert_eq!(
            combine([single, settling, single]),
            (range(0.9, 1.3), Some(Unrested::StillSettling))
        );
        assert_eq!(
            combine([settling, single, noise]),
            (Repeatability::NotMeasured, Some(Unrested::Noise))
        );
        assert_eq!(combine([single, single, moving]), (range(0.8, 1.2), None));
    }
    #[test]
    fn n1806_noise_width_is_not_a_scalar_and_keeps_reason() {
        use super::super::settle::NoiseRange;
        let take = |state, low, high, sigma, extension| GainWindows {
            sections: [0..1, 1..2, 2..3],
            gains_db: [low, high, high],
            settling: state,
            noise_range: NoiseRange {
                observed_low: low,
                observed_high: high,
                sigma,
                extension,
            },
        };
        let single = take(Settling::Single(-3.), -3., -3., 0.0, 0.0);
        let noisy = take(
            Settling::Noise {
                low: -3.05,
                high: -2.95,
            },
            -3.02,
            -2.98,
            0.01,
            0.05,
        );
        let (value, why) = combine_with_noise([single.clone(), noisy.clone(), single.clone()]);
        assert_eq!(why, Some(Unrested::Noise));
        let Repeatability::Varying { min_db, max_db } = value else {
            panic!("finite Noise width required")
        };
        assert!(min_db <= -3.0999999 && max_db >= -2.9000001 && max_db - min_db <= 1.0);
        let wide = take(Settling::Noise { low: -9., high: 3. }, -3.1, -2.9, 0.2, 1.0);
        assert_eq!(
            combine_with_noise([single.clone(), wide, single.clone()]),
            (Repeatability::NotMeasured, Some(Unrested::Noise))
        );
        let settling = take(
            Settling::Settling {
                low: -4.,
                high: -2.,
            },
            -3.1,
            -2.9,
            0.01,
            0.2,
        );
        let (both, why) = combine_with_noise([single.clone(), settling, noisy]);
        assert_eq!(why, Some(Unrested::StillSettling));
        assert!(matches!(both,Repeatability::Varying{min_db,max_db} if min_db<=-4. && max_db>=-2.));
        let moving = take(
            Settling::Moving {
                low: -3.1,
                high: -2.9,
            },
            -3.1,
            -2.9,
            0.01,
            5.0,
        );
        let noise = take(
            Settling::Noise {
                low: -5.,
                high: -1.,
            },
            -3.02,
            -2.98,
            0.01,
            2.0,
        );
        let (observed, reason) = combine_with_noise([single.clone(), moving, noise]);
        assert_eq!(reason, None);
        assert_eq!(
            observed,
            Repeatability::Varying {
                min_db: -3.1,
                max_db: -2.9
            }
        );
        let before = combine([Settling::Single(-3.); 3]);
        let after = combine_with_noise([single.clone(), single.clone(), single]);
        assert_eq!(before, after);
        if let (Repeatability::Measured { db: a, .. }, Repeatability::Measured { db: b, .. }) =
            (before.0, after.0)
        {
            assert_eq!(a.to_bits(), b.to_bits());
        } else {
            panic!("noise-free scalar changed");
        }
    }
}

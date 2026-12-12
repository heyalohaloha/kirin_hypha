//! U28: distinguish input history from repeat-to-repeat variability.
use crate::measure_presentation::repeats::subtraction_roundoff;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Observation {
    /// Same recipe, band, alignment basis, routing and calibration.
    pub comparison_key: u128,
    /// A distinct capture for each take; repeated samples cannot count as 3 takes.
    pub capture_id: u128,
    pub gain_db: f64,
    /// None if phase was not measured reliably. No implicit zero phase.
    pub phase_deg: Option<f64>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Spread {
    pub gain_min_db: f64,
    pub gain_max_db: f64,
    pub phase_width_deg: Option<f64>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum HistoryVerdict {
    Unknown,
    Stable {
        phase_compared: bool,
    },
    History {
        loud_minus_quiet_db: f64,
        phase_delta_deg: Option<f64>,
    },
    Varying {
        quiet: Spread,
        loud: Spread,
    },
}

const GAIN_LIMIT_DB: f64 = 0.05;
const PHASE_LIMIT_DEG: f64 = 0.5;

fn wrapped(x: f64) -> f64 {
    (x + 180.0).rem_euclid(360.0) - 180.0
}

fn phase_cluster(mut p: [f64; 3]) -> (f64, f64) {
    for a in &mut p {
        *a = a.rem_euclid(360.0);
    }
    p.sort_by(f64::total_cmp);
    let gaps = [p[1] - p[0], p[2] - p[1], p[0] + 360.0 - p[2]];
    let gap = gaps
        .iter()
        .enumerate()
        .max_by(|(_, a), (_, b)| a.total_cmp(b))
        .unwrap()
        .0;
    (360.0 - gaps[gap], wrapped(p[(gap + 2) % 3]))
}

fn stats(x: [Observation; 3], phase_is_complete: bool) -> (Spread, f64, Option<f64>) {
    let mut g = x.map(|x| x.gain_db);
    g.sort_by(f64::total_cmp);
    let phase = phase_is_complete.then(|| phase_cluster(x.map(|x| x.phase_deg.unwrap())));
    let s = Spread {
        gain_min_db: g[0],
        gain_max_db: g[2],
        phase_width_deg: phase.map(|p| p.0),
    };
    (s, g[1], phase.map(|p| p.1))
}

pub fn classify_history(quiet: [Observation; 3], loud: [Observation; 3]) -> HistoryVerdict {
    let all = [quiet[0], quiet[1], quiet[2], loud[0], loud[1], loud[2]];
    let key = all[0].comparison_key;
    for (i, a) in all.iter().enumerate() {
        if a.comparison_key != key
            || !a.gain_db.is_finite()
            || a.gain_db.abs() > 1000.0
            || a.phase_deg.is_some_and(|v| !v.is_finite() || v.abs() > 1e9)
            || all[..i].iter().any(|o| o.capture_id == a.capture_id)
        {
            return HistoryVerdict::Unknown;
        }
    }
    let complete = all.iter().all(|x| x.phase_deg.is_some());
    let (q, q_gain, q_phase) = stats(quiet, complete);
    let (l, l_gain, l_phase) = stats(loud, complete);
    let vague = |s: Spread| {
        s.gain_max_db - s.gain_min_db
            > GAIN_LIMIT_DB + subtraction_roundoff(s.gain_max_db, s.gain_min_db, GAIN_LIMIT_DB)
            || s.phase_width_deg.is_some_and(|p| p > PHASE_LIMIT_DEG)
    };
    if vague(q) || vague(l) {
        return HistoryVerdict::Varying { quiet: q, loud: l };
    }
    let phase_delta_deg = q_phase.zip(l_phase).map(|(a, b)| wrapped(b - a));
    let loud_minus_quiet_db = l_gain - q_gain;
    if loud_minus_quiet_db.abs()
        > GAIN_LIMIT_DB + subtraction_roundoff(l_gain, q_gain, GAIN_LIMIT_DB)
        || phase_delta_deg.is_some_and(|p| p.abs() > PHASE_LIMIT_DEG)
    {
        HistoryVerdict::History {
            loud_minus_quiet_db,
            phase_delta_deg,
        }
    } else {
        HistoryVerdict::Stable {
            phase_compared: complete,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn takes(start: u128, gain: [f64; 3], phase: [Option<f64>; 3]) -> [Observation; 3] {
        std::array::from_fn(|i| Observation {
            comparison_key: 9,
            capture_id: start + i as u128,
            gain_db: gain[i],
            phase_deg: phase[i],
        })
    }
    #[test]
    fn long_release_has_history_stationary_eq_does_not() {
        let q = takes(0, [0.0; 3], [Some(179.9); 3]);
        let g = -6.0 * (-0.12_f64 / 0.5).exp();
        let c = takes(3, [g; 3], [Some(179.9); 3]);
        assert!(
            matches!(classify_history(q,c),HistoryVerdict::History{loud_minus_quiet_db:v,..} if v< -4.0)
        );
        let phases = [Some(179.99), Some(-180.0), Some(-179.99)];
        let l = takes(3, [-0.02; 3], phases);
        assert_eq!(
            classify_history(q, l),
            HistoryVerdict::Stable {
                phase_compared: true
            }
        );
    }
    #[test]
    fn varying_precedes_history_and_missing_phase_is_not_invented() {
        let q = takes(0, [0.0; 3], [None; 3]);
        let l = takes(3, [-4.0, -4.31, -4.14], [None; 3]);
        assert!(matches!(
            classify_history(q, l),
            HistoryVerdict::Varying { .. }
        ));
        assert_eq!(
            classify_history(q, takes(3, [0.0; 3], [None; 3])),
            HistoryVerdict::Stable {
                phase_compared: false
            }
        );
        assert_eq!(classify_history(q, q), HistoryVerdict::Unknown);
    }
}

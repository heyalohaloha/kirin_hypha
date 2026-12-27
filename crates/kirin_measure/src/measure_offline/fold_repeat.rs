//! FOLD: one dwell is one observation. Never concatenate frequencies or
//! lengthen capture; the three physical returns provide repeatability.
use super::{
    aliasing::AliasMapPoint,
    distortion::{resolution, CAPTURE_RATIO},
    harmonics::Level,
    intermodulation::coherent_peak_spectrum,
};
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum FoldRepeat {
    Measured { db: f64 },
    Varying { low: f64, high: f64 },
    Noise,
    Floor,
    OutOfRange,
}
#[derive(Clone, Debug)]
pub struct FoldUncertainty {
    pub total: Option<f64>,
    pub orders: Vec<Option<f64>>,
}
/// The existing noise witness is sqrt(16*mean complex power). Convert
/// to a quadrature sigma by sqrt(32); hum/spill increases the estimate.
/// Sum separate detected amplitude uncertainties conservatively; no noise
/// subtraction or promotion of a below-floor line.
pub fn uncertainty(
    post: &[f64],
    fs: f64,
    carrier: usize,
    point: &AliasMapPoint,
) -> Option<FoldUncertainty> {
    if post.len() < 32 || !fs.is_finite() || post.iter().any(|v| !v.is_finite()) {
        return None;
    }
    let p = coherent_peak_spectrum(post);
    let df = fs / post.len() as f64;
    let reference = *p.get(carrier)?;
    if reference <= 0. {
        return None;
    }
    let lines = (1..=64)
        .map(|h| {
            let k = (h * carrier) % post.len();
            k.min(post.len() - k)
        })
        .collect::<Vec<_>>();
    let noise =
        |k: usize| resolution(&p, df, k, &lines).max(CAPTURE_RATIO * reference) / 32_f64.sqrt();
    let carrier_sigma = noise(carrier);
    let (mut total, mut sum_sigma) = (0., 0.);
    let mut orders = Vec::new();
    for f in &point.folds {
        if matches!(f.relative_db, Level::ObservedDb(_)) {
            let k = (f.output_hz / df).round() as usize;
            let a = *p.get(k)?;
            if a <= 0. {
                return None;
            }
            let s = noise(k);
            total += a;
            sum_sigma += s;
            orders.push(Some(
                20. / 10_f64.ln() * (s / a).hypot(carrier_sigma / reference),
            ));
        } else {
            orders.push(None);
        }
    }
    let total = matches!(point.candidate_total_db, Level::ObservedDb(_))
        .then(|| 20. / 10_f64.ln() * (sum_sigma / total).hypot(carrier_sigma / reference))
        .filter(|v| v.is_finite());
    Some(FoldUncertainty { total, orders })
}
pub fn compare(levels: [Level; 3], sigmas: [Option<f64>; 3]) -> FoldRepeat {
    if levels.contains(&Level::BelowFloor) {
        return FoldRepeat::Floor;
    }
    if levels.contains(&Level::OutOfRange) {
        return FoldRepeat::OutOfRange;
    }
    let [Level::ObservedDb(a), Level::ObservedDb(b), Level::ObservedDb(c)] = levels else {
        return FoldRepeat::Noise;
    };
    let [Some(x), Some(y), Some(z)] = sigmas else {
        return FoldRepeat::Noise;
    };
    if ![a, b, c, x, y, z].into_iter().all(f64::is_finite) || x < 0. || y < 0. || z < 0. {
        return FoldRepeat::Noise;
    }
    let mut g = [a, b, c];
    g.sort_by(f64::total_cmp);
    let w = g[2] - g[0];
    let s = x.max(y).max(z);
    if w > 0.5 + 5. * s {
        FoldRepeat::Varying {
            low: g[0],
            high: g[2],
        }
    } else if w + 3.3 * s <= 1. {
        FoldRepeat::Measured { db: g[1] }
    } else {
        FoldRepeat::Noise
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn four_states_are_distinct() {
        let db = |x| Level::ObservedDb(x);
        assert!(matches!(
            compare([db(-30.); 3], [Some(0.01); 3]),
            FoldRepeat::Measured { .. }
        ));
        assert!(matches!(
            compare([db(-31.), db(-30.), db(-29.)], [Some(0.01); 3]),
            FoldRepeat::Varying { .. }
        ));
        assert_eq!(compare([db(-30.); 3], [Some(0.4); 3]), FoldRepeat::Noise);
        assert_eq!(
            compare([db(-30.), Level::BelowFloor, db(-29.)], [Some(0.01); 3]),
            FoldRepeat::Floor
        );
    }
}

#[derive(Clone, Copy, Debug)]
pub struct FoldDwell {
    pub hz: f64,
    pub values: [Level; 3],
    pub sigma: [Option<f64>; 3],
    pub upper: [Option<f64>; 3],
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct FoldMax {
    pub state: u32,
    pub reason: u32, // 0 measured/varying; 1 all floor; 2 unresolved
    pub values: [f64; 3],
    pub chosen_hz: [f64; 3],
}
pub fn maximum(dwells: &[FoldDwell]) -> FoldMax {
    let mut max = [f64::NEG_INFINITY; 3];
    let mut hz = [0.; 3];
    let mut sig = [0.; 3];
    let mut upper = f64::NEG_INFINITY;
    let mut all_floor = true;
    let mut floor = f64::NEG_INFINITY;
    for d in dwells {
        let verdict = compare(d.values, d.sigma);
        all_floor &= d.values.iter().all(|v| *v == Level::BelowFloor);
        if matches!(
            verdict,
            FoldRepeat::Measured { .. } | FoldRepeat::Varying { .. }
        ) {
            for t in 0..3 {
                if let (Level::ObservedDb(db), Some(s)) = (d.values[t], d.sigma[t]) {
                    if db > max[t] {
                        max[t] = db;
                        hz[t] = d.hz;
                        sig[t] = s;
                    }
                }
            }
        } else {
            for v in d.upper.into_iter().flatten() {
                if v.is_finite() {
                    floor = floor.max(v);
                }
            }
            let observed = d
                .values
                .iter()
                .filter_map(|v| match v {
                    Level::ObservedDb(db) => Some(*db),
                    _ => None,
                })
                .fold(f64::NEG_INFINITY, f64::max);
            let s = d.sigma.into_iter().flatten().fold(0_f64, f64::max);
            let mut u = d
                .upper
                .into_iter()
                .flatten()
                .fold(observed + 3.3 * s, f64::max);
            if d.values
                .iter()
                .zip(d.upper)
                .any(|(v, limit)| *v == Level::BelowFloor && limit.is_none())
            {
                u = f64::INFINITY;
            }
            if matches!(verdict, FoldRepeat::OutOfRange) {
                u = f64::INFINITY;
            }
            upper = upper.max(u);
        }
    }
    let unavailable = |reason, value| FoldMax {
        state: 0,
        reason,
        values: [value; 3],
        chosen_hz: hz,
    };
    if all_floor {
        return unavailable(1, if floor.is_finite() { floor } else { 0. });
    }
    if max.iter().any(|x| !x.is_finite()) {
        return unavailable(2, 0.);
    }
    let mut sorted = max;
    sorted.sort_by(f64::total_cmp);
    let width = sorted[2] - sorted[0];
    let s = sig.into_iter().fold(0_f64, f64::max);
    let (state, reason) = if upper > sorted[2] {
        (0, 2)
    } else if width > 0.5 + 5. * s {
        (2, 0)
    } else if width + 3.3 * s <= 1. {
        (1, 0)
    } else {
        (0, 2)
    };
    FoldMax {
        state,
        reason,
        values: sorted,
        chosen_hz: hz,
    }
}

#[cfg(test)]
mod max_tests {
    use super::*;
    fn dwell(hz: f64, values: [f64; 3]) -> FoldDwell {
        FoldDwell {
            hz,
            values: values.map(Level::ObservedDb),
            sigma: [Some(0.01); 3],
            upper: [None; 3],
        }
    }
    #[test]
    fn maximum_is_selected_per_capture() {
        let data = [
            dwell(100., [-30., -35., -35.]),
            dwell(200., [-35., -30., -35.]),
            dwell(300., [-35., -35., -30.]),
            dwell(400., [-80., -75., -80.]),
        ];
        let m = maximum(&data);
        assert_eq!(m.state, 1);
        assert_eq!(m.values, [-30.; 3]);
        assert_eq!(m.chosen_hz, [100., 200., 300.]);
    }
    #[test]
    fn competing_upper_bound_is_not_a_number() {
        let d = dwell(100., [-30.; 3]);
        let noise = FoldDwell {
            hz: 200.,
            values: [Level::ObservedDb(-29.); 3],
            sigma: [Some(0.4); 3],
            upper: [Some(-28.); 3],
        };
        let m = maximum(&[d, noise]);
        assert_eq!((m.state, m.reason), (0, 2));
        assert_eq!(m.values, [-30.; 3]);
    }
    #[test]
    fn true_floor_bound_and_range_are_distinct() {
        let d = FoldDwell {
            hz: 100.,
            values: [Level::BelowFloor; 3],
            sigma: [None; 3],
            upper: [Some(-60.), Some(-55.), Some(-50.)],
        };
        let m = maximum(&[d]);
        assert_eq!((m.state, m.reason), (0, 1));
        assert_eq!(m.values, [-50.; 3]);
        let v = maximum(&[dwell(200., [-30., -29., -28.])]);
        assert_eq!((v.state, v.reason), (2, 0));
        assert_eq!(v.values, [-30., -29., -28.]);
    }
}

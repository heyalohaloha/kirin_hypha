//! U20: measured gain/THD points and non-destructive refinement suggestions.
use super::harmonics::{
    analyze_coherent_tone, repeatability, InvalidCapture, Level, Repeatability,
};
use std::collections::{BTreeMap, BTreeSet};

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub struct GridKey {
    pub bin: usize,
    /// Commanded PRE peak level in milli-dBFS; actual PRE is reported separately.
    pub input_mdbfs: i32,
}

pub struct GridTake<'a> {
    pub capture_id: u128,
    pub recipe_id: u128,
    pub pre: &'a [f64],
    pub post: &'a [f64],
    pub quiet_post: Option<&'a [f64]>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct GridPoint {
    pub key: GridKey,
    pub hz: f64,
    pub measured_pre_peak_dbfs: f64,
    pub gain: Repeatability,
    pub thd: Repeatability,
}

pub fn level_frequency_point(
    key: GridKey,
    fs: f64,
    takes: [GridTake<'_>; 3],
) -> Result<GridPoint, InvalidCapture> {
    if !(-160_000..=0).contains(&key.input_mdbfs)
        || takes[1].pre.len() != takes[0].pre.len()
        || takes[2].pre.len() != takes[0].pre.len()
        || takes[1].recipe_id != takes[0].recipe_id
        || takes[2].recipe_id != takes[0].recipe_id
        || takes[1].capture_id == takes[0].capture_id
        || takes[2].capture_id == takes[0].capture_id
        || takes[1].capture_id == takes[2].capture_id
    {
        return Err(InvalidCapture::Shape);
    }
    let mut actual = [0.0; 3];
    let mut gain = [None; 3];
    let mut thd = [None; 3];
    let mut hz = 0.0;
    let commanded = key.input_mdbfs as f64 / 1000.0;
    for (i, t) in takes.into_iter().enumerate() {
        let a = analyze_coherent_tone(t.pre, t.post, t.quiet_post, fs, key.bin)?;
        actual[i] = a.pre_fundamental_dbfs + 10.0 * 2.0_f64.log10();
        // A wrong probe level must not populate a different grid point.
        if (actual[i] - commanded).abs() > 0.10 {
            return Err(InvalidCapture::IncoherentPre);
        }
        hz = a.fundamental_hz;
        gain[i] = Some(Level::ObservedDb(
            a.post_fundamental_dbfs - a.pre_fundamental_dbfs,
        ));
        thd[i] = Some(a.thd_db);
    }
    actual.sort_by(f64::total_cmp);
    Ok(GridPoint {
        key,
        hz,
        measured_pre_peak_dbfs: actual[1],
        gain: repeatability(gain),
        thd: repeatability(thd),
    })
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Refinement {
    /// New locations to measure. They are never interpreted as data.
    pub new_points: Vec<GridKey>,
    /// Recheck the same recipe rather than interpolate across an unstable cell.
    pub verify_again: Vec<GridKey>,
}

fn verified(s: Repeatability) -> Option<f64> {
    match s {
        Repeatability::Measured { db, .. } if db.is_finite() => Some(db),
        _ => None,
    }
}
fn differs(a: GridPoint, b: GridPoint) -> bool {
    let moved = |a, b| {
        verified(a)
            .zip(verified(b))
            .is_some_and(|(a, b)| (a - b).abs() > 0.5)
    };
    moved(a.gain, b.gain) || moved(a.thd, b.thd)
}
fn wide(s: Repeatability) -> bool {
    matches!(s,Repeatability::Varying{min_db,max_db} if max_db-min_db>0.1)
}

/// Find neighboring measured changes. Refine vertical gaps to quarter steps
/// (6 dB → 1.5 dB), horizontal gaps by a log-frequency midpoint. Supply points
/// only from the same sample rate, FFT length, routing, and calibration.
pub fn suggest_refinement(points: &[GridPoint]) -> Option<Refinement> {
    if points.len() > 4096 {
        return None;
    }
    let mut known = BTreeSet::new();
    let mut rows: BTreeMap<i32, Vec<GridPoint>> = BTreeMap::new();
    let mut cols: BTreeMap<usize, Vec<GridPoint>> = BTreeMap::new();
    let mut verify_again = BTreeSet::new();
    let mut new = BTreeSet::new();
    for &p in points {
        if !(1..=1_048_576).contains(&p.key.bin)
            || !(-160_000..=0).contains(&p.key.input_mdbfs)
            || !p.hz.is_finite()
            || p.hz <= 0.0
            || !known.insert(p.key)
        {
            return None;
        }
        rows.entry(p.key.input_mdbfs).or_default().push(p);
        cols.entry(p.key.bin).or_default().push(p);
        if wide(p.gain) || wide(p.thd) {
            verify_again.insert(p.key);
        }
    }
    for (level, mut row) in rows {
        row.sort_by_key(|p| p.key.bin);
        for w in row.windows(2) {
            let (a, b) = (w[0].key.bin, w[1].key.bin);
            if differs(w[0], w[1])
                || wide(w[0].gain)
                || wide(w[1].gain)
                || wide(w[0].thd)
                || wide(w[1].thd)
            {
                let m = (a as f64 * b as f64).sqrt().round() as usize;
                if a < m && m < b {
                    new.insert(GridKey {
                        bin: m,
                        input_mdbfs: level,
                    });
                }
            }
        }
    }
    for (bin, mut col) in cols {
        col.sort_by_key(|p| p.key.input_mdbfs);
        for w in col.windows(2) {
            if !differs(w[0], w[1])
                && !wide(w[0].gain)
                && !wide(w[1].gain)
                && !wide(w[0].thd)
                && !wide(w[1].thd)
            {
                continue;
            }
            let (a, b) = (w[0].key.input_mdbfs, w[1].key.input_mdbfs);
            for i in 1..4 {
                let m = a + (b - a) * i / 4;
                if a < m && m < b {
                    new.insert(GridKey {
                        bin,
                        input_mdbfs: m,
                    });
                }
            }
        }
    }
    Some(Refinement {
        new_points: new.difference(&known).copied().collect(),
        verify_again: verify_again.into_iter().collect(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn measure(bin: usize, level: i32, amount_db: f64) -> GridPoint {
        let n = 4096;
        let amp = 10.0_f64.powf(level as f64 / 20_000.0);
        let pre: Vec<_> = (0..n)
            .map(|i| amp * (std::f64::consts::TAU * bin as f64 * i as f64 / n as f64).sin())
            .collect();
        let post: Vec<_> = pre
            .iter()
            .map(|x| x * 10.0_f64.powf(amount_db / 20.0))
            .collect();
        level_frequency_point(
            GridKey {
                bin,
                input_mdbfs: level,
            },
            48_000.0,
            std::array::from_fn(|i| GridTake {
                capture_id: i as u128,
                recipe_id: 1,
                pre: &pre,
                post: &post,
                quiet_post: None,
            }),
        )
        .unwrap()
    }
    #[test]
    fn known_level_and_frequency_dependent_gain_is_measured_and_refines() {
        let a = measure(64, -12_000, 0.0);
        let b = measure(80, -12_000, -1.2);
        let c = measure(64, -6_000, -1.5);
        for (p, target) in [(a, 0.0), (b, -1.2), (c, -1.5)] {
            assert!((verified(p.gain).unwrap() - target).abs() < 0.05);
        }
        let r = suggest_refinement(&[a, b, c]).unwrap();
        assert!(r.new_points.contains(&GridKey {
            bin: 72,
            input_mdbfs: -12_000
        }));
        assert!(r.new_points.contains(&GridKey {
            bin: 64,
            input_mdbfs: -10_500
        }));
        assert!(r.new_points.contains(&GridKey {
            bin: 64,
            input_mdbfs: -7_500
        }));
        assert!(r.verify_again.is_empty());
    }
}

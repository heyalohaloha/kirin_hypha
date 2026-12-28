//! U20: measured gain/THD points and non-destructive refinement suggestions.
pub use super::gain_judgement::{judge_gain, Unrested};
use super::harmonics::{
    analyze_captured_tone, repeatability, InvalidCapture, Level, Repeatability,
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
    /// The largest upper limit of the takes that found no distortion.
    pub thd_limit_db: Option<f64>,
    /// Why the gain is not one value, when a take had not come to rest.
    pub unrested: Option<Unrested>,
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
    let repeated_exact = takes[0].post == takes[1].post && takes[0].post == takes[2].post;
    let mut actual = [0.0; 3];
    let mut gain = [None; 3];
    let mut thd = [None; 3];
    let mut temporal = Vec::with_capacity(3);
    let mut thd_limit_db = None::<f64>;
    let mut hz = 0.0;
    let commanded = key.input_mdbfs as f64 / 1000.0;
    let below_crest = sample_peak_below_crest_db(key.bin, takes[0].pre.len());
    for (i, t) in takes.into_iter().enumerate() {
        let a = analyze_captured_tone(t.pre, t.post, t.quiet_post, fs, key.bin)?;
        // The command is a sample peak, so compare sample peaks: the measured
        // waveform amplitude less what the samples miss of its crest.
        actual[i] = a.pre_fundamental_dbfs + 10.0 * 2.0_f64.log10() + below_crest;
        // A wrong probe level must not populate a different grid point.
        if (actual[i] - commanded).abs() > 0.10 {
            return Err(InvalidCapture::IncoherentPre);
        }
        hz = a.fundamental_hz;
        gain[i] = Some(Level::ObservedDb(
            a.post_fundamental_dbfs - a.pre_fundamental_dbfs,
        ));
        let mut evidence = super::harmonic_temporal::evidence(t.post, fs, hz);
        if repeated_exact {
            if let Some(ref mut ev) = evidence {
                super::harmonic_temporal::deterministic_repeat(ev);
            }
        }
        temporal.push(evidence);
        if let Some(local) =
            super::harmonic_steady::last_window(t.pre, t.post, t.quiet_post, fs, &a, None)
        {
            thd[i] = Some(local.thd_db);
            if let Some(limit) = local.thd_limit_db {
                thd_limit_db = Some(thd_limit_db.map_or(limit, |m| m.max(limit)));
            }
        }
    }
    // No scalar from a transient, short or unqualified capture.
    let thd = if thd.iter().all(|v| matches!(v, Some(Level::BelowFloor))) {
        Repeatability::BelowFloor
    } else if let [Some(a), Some(b), Some(c)] = &temporal[..] {
        match super::harmonic_temporal::evidence_verdict([a.clone(), b.clone(), c.clone()]) {
            super::harmonic_temporal::TemporalVerdict::SingleAllowed => {
                if let [Some(Level::ObservedDb(x)), Some(Level::ObservedDb(y)), Some(Level::ObservedDb(z))] =
                    thd
                {
                    match repeatability(thd) {
                        Repeatability::Measured { spread_db, .. } => Repeatability::Measured {
                            db: super::distortion_settlement::power_mean_db([x, y, z])
                                .ok_or(InvalidCapture::NonFinite)?,
                            spread_db,
                        },
                        other => other,
                    }
                } else {
                    repeatability(thd)
                }
            }
            super::harmonic_temporal::TemporalVerdict::Varying { low, high }
            | super::harmonic_temporal::TemporalVerdict::NoiseRange { low, high } => {
                Repeatability::Varying {
                    min_db: low,
                    max_db: high,
                }
            }
            _ => Repeatability::NotMeasured,
        }
    } else {
        Repeatability::NotMeasured
    };
    actual.sort_by(f64::total_cmp);
    Ok(GridPoint {
        key,
        hz,
        measured_pre_peak_dbfs: actual[1],
        gain: repeatability(gain),
        thd,
        thd_limit_db,
        unrested: None,
    })
}

/// The generator scales the largest sample of `sin(2 pi bin n / len)` to the
/// commanded peak. How far that sample lies under the waveform's own crest
/// (0 dB or below): at 8 kHz and 48 kHz the samples stop at sin(60 degrees).
fn sample_peak_below_crest_db(bin: usize, len: usize) -> f64 {
    if len == 0 {
        return 0.0;
    }
    let largest = (0..len)
        .map(|n| {
            let turn = (bin as u128 * n as u128 % len as u128) as f64 / len as f64;
            (std::f64::consts::TAU * turn).sin().abs()
        })
        .fold(0.0, f64::max);
    if largest > 0.0 {
        20.0 * largest.log10()
    } else {
        0.0
    }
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

    /// The generator's own table: the sample peak is what was asked for.
    fn table(rate: u32, hz: f64, db: f64) -> Vec<f64> {
        use crate::measure_probe_signal::{Probe, ProbePlan};
        let table = ProbePlan {
            rate_hz: rate,
            seed: 1,
            sync_peak_dbfs: None,
            probe: Probe::Sine {
                hz,
                frames: rate,
                peak_dbfs: db,
            },
        }
        .build_offline()
        .unwrap();
        table.samples().iter().map(|&v| f64::from(v)).collect()
    }

    fn point(rate: u32, hz: f64, db: f64, gain: f64) -> Result<GridPoint, InvalidCapture> {
        let pre = table(rate, hz, db);
        let post: Vec<_> = pre.iter().map(|x| x * gain).collect();
        let key = GridKey {
            bin: hz as usize,
            input_mdbfs: (db * 1000.0) as i32,
        };
        level_frequency_point(
            key,
            f64::from(rate),
            std::array::from_fn(|i| GridTake {
                capture_id: i as u128,
                recipe_id: 1,
                pre: &pre,
                post: &post,
                quiet_post: None,
            }),
        )
    }

    #[test]
    fn a_sine_whose_samples_miss_its_crest_is_still_accepted() {
        // At 8 kHz and 48 kHz the samples only reach sin(60 degrees): the
        // waveform is 1.25 dB above the sample peak that was asked for.
        for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
            for hz in [1_000.0, 8_000.0, 11_025.0, 16_000.0] {
                for gain_db in [0.0, -6.0] {
                    let gain = 10f64.powf(gain_db / 20.0);
                    let p = point(rate, hz, -18.0, gain)
                        .unwrap_or_else(|e| panic!("{rate} {hz} {e:?}"));
                    assert!(
                        (p.measured_pre_peak_dbfs + 18.0).abs() < 0.01,
                        "{rate} {hz}: {}",
                        p.measured_pre_peak_dbfs
                    );
                    let read = verified(p.gain).unwrap();
                    assert!((read - gain_db).abs() < 1e-4, "{rate} {hz}: {read}");
                }
            }
        }
    }

    #[test]
    fn a_wrong_probe_level_is_still_refused() {
        for hz in [1_000.0, 8_000.0, 16_000.0] {
            let pre = table(48_000, hz, -19.0);
            let key = GridKey {
                bin: hz as usize,
                input_mdbfs: -18_000,
            };
            let takes = std::array::from_fn(|i| GridTake {
                capture_id: i as u128,
                recipe_id: 1,
                pre: &pre,
                post: &pre,
                quiet_post: None,
            });
            assert!(level_frequency_point(key, 48_000.0, takes).is_err(), "{hz}");
        }
    }
}

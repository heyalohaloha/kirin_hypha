//! SIGNAL only: a distortion reading that is not clearly above the test tone's
//! own is the floor of the f32 tone, not a property of the chain. It is kept as
//! "below floor" with the bound, never as a measured number. AUTO is unchanged.
use super::{MetricPlan, ObservedMetrics, Reading, VerifiedTake};
use kirin_measure::measure_offline::harmonics::{
    analyze_coherent_tone, Harmonics, Level, Repeatability,
};

/// A reading this close to the source's own cannot be told apart from it: at
/// +6 dB the source still supplies a quarter of the measured power.
pub(crate) const SOURCE_MARGIN_DB: f64 = 6.0;

/// The emitted tone read with the analyser and bin of the takes, PRE as POST.
pub(super) fn source_tone(
    metric: MetricPlan<'_>,
    takes: &[VerifiedTake],
    rate: u32,
) -> Option<Box<Harmonics>> {
    let source: Vec<f64> = takes.first()?.source().iter().map(|&x| x.into()).collect();
    let bin = match metric {
        MetricPlan::Grid(key) => key.bin,
        MetricPlan::ToneGroup(_) => {
            (1000. * source.len() as f64 / f64::from(rate)).round() as usize
        }
        _ => return None,
    };
    analyze_coherent_tone(&source, &source, None, rate.into(), bin)
        .ok()
        .map(Box::new)
}

fn observed(level: Level) -> Option<f64> {
    match level {
        Level::ObservedDb(db) if db.is_finite() => Some(db),
        _ => None,
    }
}

/// The bound when `db` is within the margin of the source's `own`.
fn bound(db: f64, own: Option<f64>) -> Option<f64> {
    own.filter(|&own| db <= own + SOURCE_MARGIN_DB)
        .map(|own| own.max(db))
}

fn limit_level(level: &mut Level, own: Level, limit: &mut Option<f64>) {
    let Some(top) = observed(*level).and_then(|db| bound(db, observed(own))) else {
        return;
    };
    *level = Level::BelowFloor;
    *limit = Some(limit.map_or(top, |l| l.max(top)));
}

fn limit_repeat(reading: &mut Repeatability, own: Level) -> Option<f64> {
    let highest = match *reading {
        Repeatability::Measured { db, .. } => db,
        Repeatability::Varying { max_db, .. } => max_db,
        _ => return None,
    };
    let top = bound(highest, observed(own))?;
    *reading = Repeatability::BelowFloor;
    Some(top)
}

impl ObservedMetrics {
    /// Screen and file read the same result, so this is applied to the result.
    pub(crate) fn limit_by_source(&mut self) {
        let Some(own) = self.source_tone.as_deref() else {
            return;
        };
        match &mut self.reading {
            Reading::Grid(point) => self.limit_db = limit_repeat(&mut point.thd, own.thd_db),
            Reading::ToneGroup(Some(takes)) => {
                let mut limit = None;
                for take in takes.iter_mut() {
                    limit_level(&mut take.thd_db, own.thd_db, &mut limit);
                    limit_level(&mut take.thdn_db, own.thdn_db, &mut None);
                    for (order, source) in take.harmonics.iter_mut().zip(&own.harmonics) {
                        limit_level(&mut order.post_dbc, source.post_dbc, &mut None);
                    }
                }
                self.limit_db = limit;
            }
            _ => (),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_reading_within_the_margin_is_the_floor_and_above_it_is_measured() {
        let own = Level::ObservedDb(-152.6);
        for db in [-160.0, -152.6, -146.6] {
            let mut reading = Repeatability::Measured { db, spread_db: 0.0 };
            let limit = limit_repeat(&mut reading, own).unwrap();
            assert_eq!(reading, Repeatability::BelowFloor, "{db}");
            assert_eq!(limit, db.max(-152.6));
        }
        let mut reading = Repeatability::Measured {
            db: -146.5,
            spread_db: 0.0,
        };
        assert_eq!(limit_repeat(&mut reading, own), None);
        assert!(matches!(reading, Repeatability::Measured { .. }));
    }

    #[test]
    fn a_variation_reaching_above_the_margin_stays_a_variation() {
        let own = Level::ObservedDb(-152.6);
        let mut wide = Repeatability::Varying {
            min_db: -153.0,
            max_db: -90.0,
        };
        assert_eq!(limit_repeat(&mut wide, own), None);
        assert!(matches!(wide, Repeatability::Varying { .. }));
        let mut low = Repeatability::Varying {
            min_db: -153.0,
            max_db: -150.0,
        };
        assert_eq!(limit_repeat(&mut low, own), Some(-150.0));
        assert_eq!(low, Repeatability::BelowFloor);
    }

    #[test]
    fn a_source_without_its_own_reading_limits_nothing() {
        let mut level = Level::ObservedDb(-170.0);
        limit_level(&mut level, Level::BelowFloor, &mut None);
        assert_eq!(level, Level::ObservedDb(-170.0));
    }
}

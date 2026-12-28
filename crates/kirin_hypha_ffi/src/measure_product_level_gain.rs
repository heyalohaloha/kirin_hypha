//! The gain of a level point as its row carries it.
use super::ResultPoint;
use kirin_measure::measure_offline::{
    harmonics::Repeatability,
    level_frequency::{GridPoint, Unrested},
};

impl ResultPoint {
    /// The gain of a level point. `levels[2][4]` names its state: 0 measured,
    /// 1 varying, 2 not measured, 3 below floor, 4 out of range, 5 still
    /// settling (a range only), 7 too short to read, 8 noise (no number), 9 noise
    /// (bounded range). A point with a reason
    /// carries no one number: not the median take either.
    pub(in super::super) fn gain(&mut self, g: &GridPoint) {
        let code = match (g.gain, g.unrested) {
            (Repeatability::Measured { db, .. }, _) => {
                self.value = db;
                0.
            }
            (Repeatability::Varying { min_db, max_db }, Some(Unrested::Noise)) => {
                if min_db.is_finite()
                    && max_db.is_finite()
                    && max_db > min_db
                    && max_db - min_db <= 1.
                {
                    self.low = min_db;
                    self.high = max_db;
                    9.
                } else {
                    (self.low, self.high) = (0., 0.);
                    8.
                }
            }
            (Repeatability::Varying { min_db, max_db }, why) => {
                self.low = min_db;
                self.high = max_db;
                if why == Some(Unrested::StillSettling) {
                    5.
                } else {
                    1.
                }
            }
            (_, Some(Unrested::Noise)) => {
                (self.low, self.high) = (0., 0.);
                8.
            }
            (_, Some(Unrested::TooShort)) => {
                (self.low, self.high) = (0., 0.);
                7.
            }
            (Repeatability::BelowFloor, _) => 3.,
            (Repeatability::OutOfRange, _) => 4.,
            _ => 2.,
        };
        if g.unrested.is_some() {
            self.value = 0.;
        }
        self.levels[2][4] = code;
    }
}

//! Non-RT second pass. No interpolation is accepted as a measured value.
use super::{Cell, Family, Observation};
use crate::measure_auto_grid::AutoGainGrid;
use crate::measure_result_owner::MeasureTicket;
use std::collections::{BTreeMap, BTreeSet};

pub(super) fn follow_up(
    grid: &AutoGainGrid,
    ticket: MeasureTicket,
    completed: &BTreeMap<u32, Observation>,
) -> Option<Vec<Cell>> {
    let mut added = Vec::new();
    let mut changed = BTreeSet::new();
    for point in grid.refinement_points(ticket)? {
        let cell = Cell::Gain(point.sixth_octave, point.input_cdbfs);
        added.push(cell);
        changed.insert(cell);
    }
    let mut knees = BTreeSet::new();
    let mut values = Vec::new();
    for sample in completed.values() {
        if let Cell::Static(level) = sample.recipe.cell {
            let min = sample.values.iter().copied().fold(f64::INFINITY, f64::min);
            let max = sample
                .values
                .iter()
                .copied()
                .fold(f64::NEG_INFINITY, f64::max);
            if max - min
                > 0.1 + crate::measure_presentation::repeats::subtraction_roundoff(min, max, 0.1)
            {
                changed.insert(sample.recipe.cell);
                continue;
            }
            values.push((level, sample.median()));
        }
    }
    values.sort_unstable_by_key(|v| v.0);
    for group in values.windows(3) {
        let [(a, x), (b, y), (c, z)] = group else {
            continue;
        };
        // A missing/unsettled step must not bridge a knee.
        if b - a > 300 || c - b > 300 || a >= b || b >= c {
            continue;
        }
        let left = (y - x) / f64::from(b - a);
        let right = (z - y) / f64::from(c - b);
        if (left - right).abs() > 8.0 * f64::EPSILON * left.abs().max(right.abs()).max(1.0) {
            for step in ((*a + 50)..*c).step_by(50) {
                if step != *b {
                    knees.insert(step);
                }
            }
        }
    }
    for level in knees {
        let cell = Cell::Static(level);
        added.push(cell);
        changed.insert(cell);
    }
    added.extend(changed.into_iter().map(|cell| match cell {
        Cell::Gain(x, y) => Cell::HistoryGain(x, y),
        Cell::Static(level) => Cell::HistoryStatic(level),
        _ => unreachable!("only gain or transfer points refine"),
    }));
    Some(added)
}

pub(super) fn initial(calibrated: bool) -> Vec<Cell> {
    use self::Family::*;
    let mut cells = vec![
        Cell::Single(Safety),
        Cell::Single(Sync),
        Cell::Single(Sweep),
        Cell::Single(Pink),
    ];
    for x in 0..31 {
        for level in (-6000..=0).step_by(600) {
            cells.push(Cell::Gain(x * 2, level));
        }
    }
    cells.push(Cell::Static(-7000));
    cells.extend((-6900..=0).step_by(300).map(Cell::Static));
    cells.extend(
        [
            AttackRelease,
            Step,
            Burst,
            Harmonics18,
            Harmonics6,
            NoiseFloor,
            Thdn,
            Smpte,
            TwinTone,
            HarmonicSweep,
            Alias,
            Left,
            Right,
            Mid,
            Side,
            Loudness,
            TruePeak,
            TruePeakPair,
        ]
        .into_iter()
        .map(Cell::Single),
    );
    if calibrated {
        cells.push(Cell::Single(Hardware));
    }
    cells.push(Cell::Single(Cpu));
    cells
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn auto_plan_families_and_coarse_take_cardinality() {
        for calibrated in [false, true] {
            let queue = initial(calibrated);
            assert_eq!(queue.iter().collect::<BTreeSet<_>>().len(), queue.len());
            assert_eq!(queue[0], Cell::Single(Family::Safety));
            assert_eq!(queue[1], Cell::Single(Family::Sync));
            assert_eq!(queue.last(), Some(&Cell::Single(Family::Cpu)));
            assert_eq!(queue.contains(&Cell::Single(Family::Hardware)), calibrated);
            let grid: Vec<_> = queue
                .iter()
                .filter(|c| matches!(c, Cell::Gain(..)))
                .collect();
            assert_eq!(grid.len(), 341);
            assert_eq!(grid.iter().map(|c| c.repeats()).sum::<usize>(), 1023);
            assert!(
                queue
                    .iter()
                    .map(|c| c.family_key())
                    .collect::<BTreeSet<_>>()
                    .len()
                    <= 64
            );
        }
    }
}

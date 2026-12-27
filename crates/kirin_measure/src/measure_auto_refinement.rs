//! Non-RT second pass. No interpolation is accepted as a measured value.
use super::{AutoPlan, Cell, Family, Observation};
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

/// Third octaves from 20 Hz; a gain cell's frequency number is twice this.
const QUICK_THIRDS: [u8; 3] = [7, 17, 26]; // nearest 100 Hz, 1 kHz, 8 kHz
const FULL_THIRDS: std::ops::RangeInclusive<u8> = 1..=29; // 25 Hz to 16 kHz

/// Both lists keep one order: safety, sync, broadband, gain (per frequency,
/// quiet to loud), static (quiet to loud), the other tests, CPU. The OS terrain
/// joins neighbours within 6 dB and 1/3 octave, so neither list is scattered.
pub(super) fn initial(plan: AutoPlan, calibrated: bool) -> Vec<Cell> {
    use self::Family::*;
    let quick = plan == AutoPlan::Quick;
    let mut cells = vec![
        Cell::Single(Safety),
        Cell::Single(Sync),
        Cell::Single(Sweep),
        Cell::Single(Pink),
    ];
    let thirds: Vec<u8> = if quick {
        QUICK_THIRDS.to_vec()
    } else {
        FULL_THIRDS.collect()
    };
    let (gain_step, gain_low) = if quick { (1200, -2400) } else { (600, -2400) };
    for third in thirds {
        for level in (gain_low..=0).step_by(gain_step) {
            cells.push(Cell::Gain(third * 2, level));
        }
    }
    // A measurement added later is one more `Single` in these two lists; the
    // time estimate and Full's reserve already leave room for it.
    let (static_low, static_step) = if quick { (-4200, 600) } else { (-3600, 300) };
    cells.extend((static_low..=0).step_by(static_step).map(Cell::Static));
    let others: &[Family] = if quick {
        &[
            AttackRelease,
            Step,
            Harmonics18,
            HarmonicSweep,
            // THD+N is Full's alone: it needs the quiet reference right before
            // it, and both together pass Quick's 6 min 30 s.
            Smpte,
            Alias,
            Left,
            Right,
            Mid,
            Side,
            Loudness,
            TruePeak,
        ]
    } else {
        &[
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
    };
    cells.extend(others.iter().copied().map(Cell::Single));
    if calibrated && !quick {
        cells.push(Cell::Single(Hardware));
    }
    cells.push(Cell::Single(Cpu));
    // Added after every earlier item, so their ordinals and values stand.
    if !quick {
        cells.extend([LowHarmonics, LowModulation, LowStep].map(Cell::Single));
    }
    cells
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn the_two_plans_have_their_fixed_items_and_order() {
        for (plan, total, gains, statics) in
            [(AutoPlan::Quick, 34, 9, 8), (AutoPlan::Full, 184, 145, 13)]
        {
            let queue = initial(plan, false);
            assert_eq!(queue.len(), total);
            assert_eq!(queue.iter().collect::<BTreeSet<_>>().len(), total);
            assert_eq!(queue[0], Cell::Single(Family::Safety));
            assert_eq!(queue[1], Cell::Single(Family::Sync));
            let low = [Family::LowHarmonics, Family::LowModulation, Family::LowStep];
            let added = if plan == AutoPlan::Full {
                &low[..]
            } else {
                &[]
            };
            let (before, after) = queue.split_at(queue.len() - added.len());
            assert_eq!(before.last(), Some(&Cell::Single(Family::Cpu)));
            assert!(after
                .iter()
                .copied()
                .eq(added.iter().copied().map(Cell::Single)));
            // THD+N reads the quiet return measured immediately before it.
            let thdn = queue.iter().position(|c| *c == Cell::Single(Family::Thdn));
            assert_eq!(thdn.is_some(), plan == AutoPlan::Full);
            if let Some(at) = thdn {
                assert_eq!(queue[at - 1], Cell::Single(Family::NoiseFloor));
            }
            let grid = queue.iter().filter(|c| matches!(c, Cell::Gain(..)));
            assert_eq!(grid.count(), gains);
            let ladder: Vec<_> = queue
                .iter()
                .filter_map(|c| match c {
                    Cell::Static(level) => Some(*level),
                    _ => None,
                })
                .collect();
            assert_eq!(ladder.len(), statics);
            assert!(ladder.windows(2).all(|w| w[0] < w[1]));
            assert_eq!(ladder.last(), Some(&0));
        }
    }

    #[test]
    #[ignore = "N1881 full generator identities at six-rate-independent controlled seed"]
    fn n1881_same_cell_recipe_not_same_ordinal() {
        use crate::measure_probe_signal::program::resolve_cell_for_layout;
        let quick: BTreeSet<_> = initial(AutoPlan::Quick, false).into_iter().collect();
        let full: BTreeSet<_> = initial(AutoPlan::Full, false).into_iter().collect();
        let shared: Vec<_> = quick.intersection(&full).copied().collect();
        assert_eq!(shared.len(), 33);
        assert_eq!(
            quick.difference(&full).copied().collect::<Vec<_>>(),
            vec![Cell::Static(-4200)]
        );
        for rate in [44_100, 48_000, 96_000, 192_000] {
            for mono in [false, true] {
                for &cell in &shared {
                    if cell == Cell::Single(Family::Cpu) {
                        continue;
                    }
                    // Two identical source definitions at a fixed seed only.
                    // Normal runs deliberately use their own seed and provenance.
                    let id = std::num::NonZeroU64::MIN;
                    let a = resolve_cell_for_layout(cell, rate, id, 1881, 0., mono);
                    let b = resolve_cell_for_layout(cell, rate, id, 1881, 0., mono);
                    match (a, b) {
                        (Ok(a), Ok(b)) => {
                            assert_eq!(a.recipe, b.recipe);
                            assert_eq!(a.program.digest(), b.program.digest());
                            let bits =
                                |x: &[f32]| x.iter().map(|v| v.to_bits()).collect::<Vec<_>>();
                            assert_eq!(
                                bits(a.program.table().samples()),
                                bits(b.program.table().samples())
                            );
                            assert_eq!(
                                a.program.table().right_samples().map(bits),
                                b.program.table().right_samples().map(bits)
                            );
                            println!(
                                "N1881_SOURCE\t{rate}\t{mono}\t{cell:?}\t{}\t{}",
                                a.recipe.frames,
                                cell.repeats()
                            );
                        }
                        (Err(a), Err(b)) => {
                            assert_eq!(format!("{a:?}"), format!("{b:?}"));
                            println!("N1881_REASON\t{rate}\t{mono}\t{cell:?}\t{a:?}");
                        }
                        _ => panic!("{rate} {mono} {cell:?}: differing source preparation"),
                    }
                }
            }
        }
    }
}

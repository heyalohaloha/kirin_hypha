//! N1865：予定の長さは、試験音を作らずに出し、旧の求め方と bit で同じ。
use super::*;

#[test]
fn n1865_presented_duration_uses_rate_and_block_not_nominal() {
    use std::time::Instant;
    let started = Instant::now();
    for rate in [44100u32, 48000, 88200, 96000, 176400, 192000, 384000] {
        for buf in [32u32, 128, 480, 512, 4096] {
            for (cell, n) in [
                (Cell::Single(Family::Sweep), 131072u64),
                (Cell::Static(-1200), u64::from(rate) * 2),
                (
                    Cell::Single(Family::Alias),
                    16 * (8192 + u64::from(rate) * 15 / 100 + u64::from(rate) / 10),
                ),
            ] {
                let rounded = ((n + 4096 + u64::from(buf) - 1) / u64::from(buf)) * u64::from(buf);
                let expected = 3. * (rounded as f64 / f64::from(rate) + 0.52) + 2. + 2. * 1.1;
                let actual = presented_cell_seconds(cell, rate, buf, false).expect("planned");
                assert!(
                    (actual - expected).abs() < 1e-9,
                    "rate={rate} buf={buf} cell={cell:?}"
                );
                println!("{rate} {buf} {cell:?} expected={expected} actual={actual}");
            }
            assert_eq!(
                presented_cell_seconds(Cell::Single(Family::Cpu), rate, buf, false),
                Some(0.)
            );
        }
        assert!(presented_cell_seconds(Cell::Single(Family::Sweep), rate, 8192, false).is_none());
    }
    println!(
        "105 frame/forecast rows; native duration {:?}",
        started.elapsed()
    );
}

mod n1865_nominal_recipe_parity {
    use super::*;
    use std::{collections::BTreeSet, num::NonZeroU64};
    fn legacy(c: Cell) -> f64 {
        crate::measure_probe_signal::program::resolve_cell(c, 48000, NonZeroU64::MIN, 1, 0.0)
            .map_or(1.0, |r| r.recipe.frames.get() as f64 / 48000.0)
    }
    fn check(c: Cell) {
        assert_eq!(body_seconds(c).to_bits(), legacy(c).to_bits(), "{c:?}");
    }
    fn fixed() -> BTreeSet<Cell> {
        use self::Family::*;
        let mut known = BTreeSet::new();
        for f in [
            Safety,
            Sync,
            Sweep,
            Pink,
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
            Hardware,
            Cpu,
            LowHarmonics,
            LowModulation,
            LowStep,
        ] {
            known.insert(Cell::Single(f));
        }
        for p in [AutoPlan::Quick, AutoPlan::Full] {
            for calibrated in [false, true] {
                known.extend(super::super::super::refinement::initial(p, calibrated));
            }
        }
        for c in known.clone() {
            if let Cell::Gain(x, y) = c {
                known.insert(Cell::HistoryGain(x, y));
            }
            if let Cell::Static(y) = c {
                known.insert(Cell::HistoryStatic(y));
            }
        }
        known
    }
    #[test]
    fn all_fixed_and_boundary_cell_lengths_match_legacy() {
        for c in fixed() {
            check(c);
        }
        for level in [-12001, -12000, -1501, -1500, -1499, 0, 1] {
            for c in [
                Cell::Gain(0, level),
                Cell::Gain(60, level),
                Cell::Static(level),
                Cell::HistoryGain(0, level),
                Cell::HistoryGain(60, level),
                Cell::HistoryStatic(level),
            ] {
                check(c);
            }
        }
    }
    #[test]
    #[ignore = "exhaustive 5002 Gain/history grid values plus 170 Static/history values; run explicit on supervisor native machine"]
    fn all_refinement_coordinates_match_legacy() {
        for x in 0..=60 {
            for level in (-6000..=0).step_by(150) {
                check(Cell::Gain(x, level));
                check(Cell::HistoryGain(x, level));
            }
        }
        for level in (-4200..=0).step_by(50) {
            check(Cell::Static(level));
            check(Cell::HistoryStatic(level));
        }
    }
}

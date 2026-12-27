//! The amplification stop compares what every lane emitted, not the left lane alone.
use super::*;

#[test]
fn return_gain_compares_every_emitted_channel() {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    let at = spec(LOGIC_AU);
    for family in [Family::Left, Family::Right, Family::Mid, Family::Side] {
        let (program, _) = auto::Journey::compile(
            &at,
            0.0,
            at.pair.run,
            NonZeroU64::new(at.pair.plan).unwrap(),
            48_000,
            Cell::Single(family),
            true,
            false,
        )
        .unwrap();
        let table = &program.tables[0];
        let right = table.right_samples().unwrap_or(table.samples());
        let unity: Vec<f32> = table
            .samples()
            .iter()
            .zip(right)
            .flat_map(|(l, r)| [*l, *r])
            .collect();
        assert!(return_gain_db(table, &unity).unwrap().abs() < 0.01);
        let hot: Vec<f32> = unity.iter().map(|x| x * 10.0).collect();
        assert!(return_gain_db(table, &hot).unwrap() > 19.99);
    }
}

/// N1875：製品の予定表（`plan.channel`）で右だけに出す項目と、刺激の字が "R" の項目が
/// 全部の項目で一致する（CSV の channel 列の側は kirin_measure の試験で同じ一覧を照らす）。
#[test]
fn only_the_right_item_is_scheduled_on_the_second_channel() {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family::*};
    let at = spec(LOGIC_AU);
    let families = [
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
    ];
    let cells = families
        .map(Cell::Single)
        .into_iter()
        .chain([Cell::Gain(34, -1200)]);
    let mut second = Vec::new();
    let mut compiled = 0;
    for cell in cells {
        let Ok((program, recipe)) = auto::Journey::compile(
            &at,
            0.0,
            at.pair.run,
            NonZeroU64::new(at.pair.plan).unwrap(),
            48_000,
            cell,
            true,
            false,
        ) else {
            continue;
        };
        compiled += 1;
        let right = program.schedule.iter().any(|plan| plan.channel == 1);
        assert_eq!(right, recipe.channel == "R", "{cell:?}");
        if right {
            assert!(program.schedule.iter().all(|plan| plan.channel == 1));
            second.push(cell);
        }
    }
    assert!(compiled >= 20, "compiled {compiled}");
    assert_eq!(second, [Cell::Single(Right)]);
}

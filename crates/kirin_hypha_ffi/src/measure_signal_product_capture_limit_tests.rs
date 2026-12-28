//! どの目的の計画も、どの rate でも組めて、捕る上限に入る。
//! 段ごとの確かめを通り抜けた穴（FOLD の余白で Alias が 8 秒の上限を超えた）の番。
use super::super::*;
use crate::measure_display_ffi::post_capture::capture_reservation;
use kirin_measure::measure_auto_inventory::session::{Cell, Family};
use kirin_measure::measure_probe_signal::{
    program::fold_margin::{dwell_frames, DWELLS},
    CAPTURE_SETTLE_SECONDS,
};

const RATES: [u32; 7] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000, 384_000];

fn cells() -> Vec<Cell> {
    let mut cells: Vec<Cell> = [
        Family::Sync,
        Family::Sweep,
        Family::Pink,
        Family::AttackRelease,
        Family::Step,
        Family::Burst,
        Family::Harmonics18,
        Family::Harmonics6,
        Family::NoiseFloor,
        Family::Thdn,
        Family::Smpte,
        Family::TwinTone,
        Family::HarmonicSweep,
        Family::Alias,
        Family::Left,
        Family::Right,
        Family::Mid,
        Family::Side,
        Family::Loudness,
        Family::TruePeak,
        Family::TruePeakPair,
        Family::LowHarmonics,
        Family::LowModulation,
        Family::LowStep,
    ]
    .into_iter()
    .map(Cell::Single)
    .collect();
    for x in 0..=60 {
        cells.push(Cell::Gain(x, -1800));
    }
    cells.push(Cell::Static(-1800));
    cells.push(Cell::HistoryGain(30, -1800));
    cells.push(Cell::HistoryStatic(-1800));
    cells
}

#[test]
fn every_purpose_compiles_within_the_capture_limit_at_every_rate() {
    let mut refused = vec![];
    for rate in RATES {
        let mut at = spec(LOGIC_AU);
        at.pair.pre.host.rate = rate;
        at.pair.post.host.rate = rate;
        for cell in cells() {
            // 帯の外の点（44.1 kHz の 20480 Hz）は、どの計画にも入らない。
            if matches!(cell, Cell::Gain(x, _) if 20. * 2f64.powf(f64::from(x) / 6.) >= 0.45 * f64::from(rate))
            {
                continue;
            }
            let compiled = auto::Journey::compile(
                &at,
                0.0,
                at.pair.run,
                NonZeroU64::new(at.pair.plan).unwrap(),
                rate,
                cell,
                true,
                false,
            );
            match compiled {
                Ok((program, _)) => {
                    let settle = u64::from(rate) * u64::from(CAPTURE_SETTLE_SECONDS);
                    for table in &program.tables {
                        let frames = table.samples().len() as u64 + settle;
                        if capture_reservation(rate, 2, frames) != Some(frames as usize * 2) {
                            refused.push(format!("{rate} {cell:?}: {frames} frames"));
                        }
                    }
                }
                Err(why) => refused.push(format!("{rate} {cell:?}: {why}")),
            }
        }
    }
    assert!(refused.is_empty(), "{}", refused.join("\n"));
}

/// 画面の合計・残り時間は、48 kHz の長さに折り返しの余白の差を足して出す。
/// その式が、実際に鳴らす並びの長さと同じになること。
#[test]
fn the_fold_time_on_screen_is_the_length_that_plays() {
    let seconds = |rate: u32| {
        let mut at = spec(LOGIC_AU);
        at.pair.pre.host.rate = rate;
        at.pair.post.host.rate = rate;
        let (program, recipe) = auto::Journey::compile(
            &at,
            0.0,
            at.pair.run,
            NonZeroU64::new(at.pair.plan).unwrap(),
            rate,
            Cell::Single(Family::Alias),
            true,
            false,
        )
        .unwrap_or_else(|why| panic!("{rate}: {why}"));
        let table = &program.tables[0];
        assert_eq!(
            recipe.frames.get(),
            (table.samples().len() - table.sync_frames()) as u64
        );
        recipe.frames.get() as f64 / f64::from(rate)
    };
    let dwell = |rate: u32| dwell_frames(rate).unwrap() as f64 / f64::from(rate) * DWELLS as f64;
    for rate in RATES {
        let shown = seconds(48_000) + dwell(rate) - dwell(48_000);
        assert!(
            (shown - seconds(rate)).abs() < 1e-9,
            "{rate}: {shown} != {}",
            seconds(rate)
        );
    }
}

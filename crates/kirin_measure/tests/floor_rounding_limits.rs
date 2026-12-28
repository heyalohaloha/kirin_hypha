//! 2^-22 の下限を使う所ごとに、f32 に丸めただけの素通しで値が 1 つも出ない事と、
//! 本物の歪み（-80 から -124 dBc）が値として残る事を確かめる。下限を 2^-20 へ上げると -124 で落ちる。
use kirin_measure::measure_offline::aliasing::analyze_folds_above_pre;
use kirin_measure::measure_offline::harmonic_steady::window_at;
use kirin_measure::measure_offline::harmonic_temporal::{
    harmonic_capture_frames, temporal_window_count, temporal_window_samples,
};
use kirin_measure::measure_offline::harmonics::{analyze_captured_tone, Level};
use kirin_measure::measure_offline::intermodulation::{analyze_imd_above_pre, ImdRecipe};
use std::f64::consts::TAU;

/// (周波数, 振幅) の和を作り、f32 を通す。
fn wave(frames: usize, lines: &[(usize, f64)]) -> Vec<f64> {
    (0..frames)
        .map(|i| {
            let v: f64 = lines
                .iter()
                .map(|&(k, a)| a * (TAU * ((k * i) % frames) as f64 / frames as f64).sin())
                .sum();
            f64::from(v as f32)
        })
        .collect()
}

fn db(l: Level) -> Option<f64> {
    match l {
        Level::ObservedDb(v) => Some(v),
        _ => None,
    }
}

/// 値として返った物のうち一番大きい dB。
fn seen(levels: impl IntoIterator<Item = Level>) -> Option<f64> {
    levels.into_iter().filter_map(db).reduce(f64::max)
}

/// 素通し（dist 0）は値なし。歪みを入れた時は expected に値が残る。
/// -124 dBc は丸めで 0.1 dB より大きく動き得るので、値がある事だけを見る。
fn check(bad: &mut Vec<String>, what: String, dist: i32, got: Option<f64>, offset: f64) {
    let ok = match (dist, got) {
        (0, got) => got.is_none(),
        (-124, got) => got.is_some(),
        (dist, Some(got)) => (got - f64::from(dist) - offset).abs() <= 0.1,
        (_, None) => false,
    };
    if !ok {
        bad.push(format!("{what} dist={dist} got={got:?}"));
    }
}

#[test]
fn floor_keeps_real_distortion_and_hides_the_rounding_of_float32() {
    let mut bad = Vec::new();
    for rate in [48_000u32, 96_000, 192_000] {
        let fs = f64::from(rate);
        for level in [0i32, -6, -20, -40] {
            let a = 10f64.powf(f64::from(level) / 20.);
            for dist in [0i32, -80, -100, -110, -118, -124] {
                let d = if dist == 0 {
                    0.
                } else {
                    10f64.powf(f64::from(dist) / 20.)
                };
                let at = |item: &str| format!("{item} rate={rate} level={level}");
                // 1 kHz の倍音（1 秒の解析）
                let n = rate as usize;
                let pre = wave(n, &[(1000, a)]);
                let post = wave(n, &[(1000, a), (3000, a * d)]);
                let m = analyze_captured_tone(&pre, &post, None, fs, 1000).unwrap();
                let h3 = m.harmonics.iter().find(|h| h.order == 3).unwrap().post_dbc;
                check(&mut bad, at("captured H3"), dist, seen([h3]), 0.);
                check(&mut bad, at("captured THD"), dist, seen([m.thd_db]), 0.);
                check(&mut bad, at("captured THD+N"), dist, seen([m.thdn_db]), 0.);
                if dist == 0 {
                    let all = m.harmonics.iter().take(17).map(|h| h.post_dbc);
                    check(&mut bad, at("captured orders"), 0, seen(all), 0.);
                }
                // 画面の THD と倍音が来る最後の窓
                let n = harmonic_capture_frames(rate) as usize;
                let bin = (1000. * n as f64 / fs).round() as usize;
                let pre = wave(n, &[(bin, a)]);
                let post = wave(n, &[(bin, a), (3 * bin, a * d)]);
                let m = analyze_captured_tone(&pre, &post, None, fs, bin).unwrap();
                let w = temporal_window_samples(n, fs, m.fundamental_hz).unwrap();
                let slot = temporal_window_count(n, fs, w).unwrap() - 1;
                let m = window_at(&pre, &post, None, fs, &m, None, slot, 18).unwrap();
                let h3 = m.harmonics.iter().find(|h| h.order == 3).unwrap().post_dbc;
                check(&mut bad, at("window H3"), dist, seen([h3]), 0.);
                check(&mut bad, at("window THD"), dist, seen([m.thd_db]), 0.);
                check(&mut bad, at("window THD+N"), dist, seen([m.thdn_db]), 0.);
                if dist == 0 {
                    let all = m.harmonics.iter().map(|h| h.post_dbc);
                    check(&mut bad, at("window orders"), 0, seen(all), 0.);
                }
                // 折り返し（7 kHz 付近、8192 点。最初に折り返す次数の所へ歪みを足す）
                let n = 8192usize;
                let k = (7000. * n as f64 / fs).round() as usize | 1;
                let order = (2..=64).find(|h| 2 * h * k > n).unwrap();
                let q = (order * k) % n;
                let q = q.min(n - q);
                let pre = wave(n, &[(k, a)]);
                let post = wave(n, &[(k, a), (q, a * d)]);
                let m = analyze_folds_above_pre(&pre, &post, fs, k, 64).unwrap();
                let fold = m.folds.iter().find(|f| f.order == order).unwrap();
                check(&mut bad, at("fold"), dist, seen([fold.relative_db]), 0.);
                if dist == 0 {
                    let all = m.folds.iter().map(|f| f.relative_db);
                    check(&mut bad, at("folds"), 0, seen(all), 0.);
                }
                // SMPTE と近接 2 音（1 秒）。SMPTE の total は両側の側帯波の深さで +6.02 dB。
                let n = rate as usize;
                for (name, lo, hi, amps, recipe, lines_at, total_offset) in [
                    (
                        "smpte",
                        60usize,
                        7000usize,
                        [0.8, 0.2],
                        ImdRecipe::Smpte,
                        vec![6940usize, 7060],
                        20. * 2f64.log10(),
                    ),
                    (
                        "twin",
                        19000,
                        20000,
                        [0.5, 0.5],
                        ImdRecipe::Difference,
                        vec![1000],
                        0.,
                    ),
                ] {
                    let base = [(lo, a * amps[0]), (hi, a * amps[1])];
                    let pre = wave(n, &base);
                    let reference = match recipe {
                        ImdRecipe::Smpte => a * amps[1],
                        ImdRecipe::Difference => a,
                    };
                    let mut lines = base.to_vec();
                    lines.extend(lines_at.iter().map(|&k| (k, reference * d)));
                    let post = wave(n, &lines);
                    let m = analyze_imd_above_pre(&pre, &post, fs, [lo, hi], recipe).unwrap();
                    let parts = m.components.iter().map(|c| c.relative_db);
                    check(
                        &mut bad,
                        at(&format!("{name} component")),
                        dist,
                        seen(parts),
                        0.,
                    );
                    check(
                        &mut bad,
                        at(&format!("{name} total")),
                        dist,
                        seen([m.total_db]),
                        total_offset,
                    );
                }
            }
        }
    }
    assert!(bad.is_empty(), "{} rows:\n{}", bad.len(), bad.join("\n"));
}

/// 左右を別に読むので、片方の歪みはもう片方の値に混ざらない。
#[test]
fn left_and_right_distortion_stay_apart() {
    let fs = 48_000.;
    let read = |order: usize, dist: f64| {
        let pre = wave(48_000, &[(1000, 0.5)]);
        let post = wave(
            48_000,
            &[(1000, 0.5), (order * 1000, 0.5 * 10f64.powf(dist / 20.))],
        );
        analyze_captured_tone(&pre, &post, None, fs, 1000).unwrap()
    };
    for (m, own, other, dist) in [(read(3, -80.), 3, 2, -80.), (read(2, -100.), 2, 3, -100.)] {
        let at = |order| {
            m.harmonics
                .iter()
                .find(|h| h.order == order)
                .unwrap()
                .post_dbc
        };
        assert!((db(at(own)).unwrap() - dist).abs() <= 0.1);
        assert!(db(at(other)).is_none());
    }
}

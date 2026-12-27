use super::*;
use std::f64::consts::PI;

fn n1825_input(case: &str, rate: u32, start: usize, frames: usize) -> Vec<f64> {
    let mut v = Vec::with_capacity(frames * 2);
    for i in start..start + frames {
        let t = i as f64 / f64::from(rate);
        let hz = if case == "inter_sample_11025" {
            11025.
        } else {
            1000.
        };
        let env = match case {
            "hits_500ms" => {
                let phase = (t % 0.5) / 0.08;
                if phase < 1. {
                    0.2 * (PI * phase.clamp(0., 1.)).sin().powi(2)
                } else {
                    0.
                }
            }
            "stops_midway" | "tail_minus60" => {
                let finish = ((t - 2.95) / 0.05).clamp(0., 1.);
                let floor = if case == "tail_minus60" { 0.001 } else { 0. };
                0.2 * (floor + (1. - floor) * (0.5 + 0.5 * (PI * finish).cos()))
            }
            _ => 0.2,
        };
        let x = env * (2. * PI * hz * t + PI / 4.).sin();
        v.push(x);
        v.push(if case == "one_channel" { 0. } else { x });
    }
    v
}
#[test]
fn n1825_engine_6_rates_against_independent_psr_oracle() {
    let table = include_str!("psr_window_truth.tsv");
    let mut engine = None;
    let mut previous = (0u32, String::new());
    let mut fail = 0;
    let mut old_error = 0;
    let mut compared = 0;
    let mut started = std::time::Instant::now();
    for line in table.lines().skip(1) {
        let row: Vec<_> = line.split('\t').collect();
        let rate: u32 = row[0].parse().unwrap();
        let case = row[1];
        let end: usize = row[2].parse().unwrap();
        let hop = (rate as usize + 5) / 10;
        if previous.0 != rate || previous.1 != case {
            if previous.0 != 0 {
                println!(
                    "timing\t{}\t{}\t{}",
                    previous.0,
                    previous.1,
                    started.elapsed().as_secs_f64()
                );
            }
            previous = (rate, case.into());
            engine = Some(MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap());
            started = std::time::Instant::now();
        }
        let e = engine.as_mut().unwrap();
        if case == "reset" && end - hop == rate as usize * 15 / 10 {
            e.reset();
        }
        if case == "nonfinite_gap" && end - hop == rate as usize * 9 / 10 {
            e.break_psr_continuity();
        }
        let output = e.push(&n1825_input(case, rate, end - hop, hop)).unwrap();
        let mut expected = row[6].parse::<f64>().ok();
        // 表の最後の行（5.5 秒）は、そこで切れる file を丸ごと補間した末尾の盛り上がりを True Peak に
        // 数えている（振幅 0.2 の正弦波の True Peak は -13.979 dBTP より上にならないのに
        // -13.867・-13.927）。流れてくる音には末尾が無いので、手の計算の値で照らす：
        // PSR = -13.979 - LUFS-S（同じ組の他の行の値）。
        if case == "inter_sample_11025" && end * 2 == rate as usize * 11 {
            if let Ok(truth_s) = row[4].parse::<f64>() {
                let truth_tp = row[5].parse::<f64>().unwrap();
                let sine_tp = 20.0 * 0.2_f64.log10();
                if truth_tp > sine_tp + 0.01 {
                    expected = Some(sine_tp - truth_s);
                }
            }
        }
        let ok = match (expected, output.psr) {
            (None, None) => true,
            (Some(a), Some(b)) => (a - b).abs() <= 0.05,
            _ => false,
        };
        compared += 1;
        old_error += u32::from(row[8] == "True");
        if !ok {
            fail += 1;
            println!(
                "mismatch\t{rate}\t{case}\t{end}\t{expected:?}\t{:?}",
                output.psr
            );
        }
    }
    println!(
        "timing\t{}\t{}\t{}",
        previous.0,
        previous.1,
        started.elapsed().as_secs_f64()
    );
    assert_eq!(compared, 2790);
    assert!(
        old_error > 0,
        "independent oracle must distinguish the old formula"
    );
    assert_eq!(fail, 0, "see native rows; do not widen 0.05 dB");
}

#[test]
fn n1825_invalid_meter_input_retires_psr_until_fresh_three_seconds() {
    use crate::meter_session::MeterSession;
    let rate = 48_000;
    let mut meter = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
    let x = n1825_input("steady", rate, 0, 4800);
    for _ in 0..30 {
        assert!(meter.push_active(&x));
    }
    assert!(meter.snapshot().current.psr.is_some());
    assert!(!meter.push_active(&[f64::NAN, 0.]));
    assert!(meter.snapshot().current.psr.is_none());
    for _ in 0..29 {
        assert!(meter.push_active(&x));
    }
    assert!(meter.snapshot().current.psr.is_none());
    assert!(meter.push_active(&x));
    assert!(meter.snapshot().current.psr.is_some());
}

fn n1855_sample(case: &str, rate: u32, i: usize) -> [f64; 2] {
    let t = i as f64 / f64::from(rate);
    let mut v = 0.2 * (2. * PI * 1000. * t + PI / 4.).sin();
    match case {
        "half_gain" => v *= 0.5,
        "floor" => v *= 1e-7,
        "phase_quarter" => v = 0.2 * (PI * i as f64 / 2. + PI / 4.).sin(),
        "hits" => {
            let ph = (t % 0.5) / 0.08;
            v *= if ph < 1. { (PI * ph).sin().powi(2) } else { 0. };
        }
        "peak_exit" => {
            let en = if (0.5..0.6).contains(&t) {
                (PI * (t - 0.5) / 0.1).sin().powi(2)
            } else {
                0.
            };
            v *= 1. + 3. * en;
        }
        "silent_tail" => {
            v *= if t < 2.9 {
                1.
            } else {
                ((3. - t) / 0.1).clamp(0., 1.)
            }
        }
        "reset" if i < rate as usize * 12 / 10 => v = 0.,
        "gap" if i < rate as usize * 8 / 10 => v = 0.,
        _ => {}
    }
    let v = f64::from(v as f32);
    [
        if case == "one_right" { 0. } else { v },
        if case == "one_left" { 0. } else { v },
    ]
}
// BS.1770-4 付属書 2 の 4 倍の補間の係数（12 次 × 4 相）。製品の code は使わない。
#[rustfmt::skip]
const N1855_BS1770_HALF: [[f64; 12]; 2] = [
    [0.001708984375, 0.010986328125, -0.0196533203125, 0.033203125, -0.0594482421875, 0.1373291015625,
     0.97216796875, -0.102294921875, 0.047607421875, -0.026611328125, 0.014892578125, -0.00830078125],
    [-0.0291748046875, 0.029296875, -0.0517578125, 0.089111328125, -0.16650390625, 0.465087890625,
     0.77978515625, -0.2003173828125, 0.1015625, -0.0582275390625, 0.033081054687, -0.0189208984375],
];

/// BS.1770-6 の低域通過（48 kHz 超）の遅れの標本数。次数は 300×率/96000 を偶数にした数で、その半分。
fn n1855_delay(rate: u32) -> usize {
    if rate <= 48_000 {
        return 0;
    }
    let order = (300.0 * f64::from(rate) / 96_000.0).round() as usize;
    (order + order % 2) / 2
}

/// 片側の 100 ms ごとの True Peak（4 倍の出力の最大、因果の畳み込み）と、音の最初と最後の標本。
/// S が遅れて読む分だけ、区切りも音の位置も同じ標本数だけ後ろへ置く。
fn n1855_bins(case: &str, rate: u32) -> (Vec<f64>, usize, usize) {
    let h = rate as usize / 10;
    let len = (f64::from(rate) * if case == "short" { 2.9 } else { 6.0 }) as usize;
    let x: Vec<_> = (0..len).map(|i| n1855_sample(case, rate, i)).collect();
    let sounding = |v: &[f64; 2]| v[0] != 0. || v[1] != 0.;
    let delay = n1855_delay(rate);
    let first = x.iter().position(sounding).unwrap() + delay;
    let last = x.iter().rposition(sounding).unwrap() + delay;
    let mut bins = vec![0.0_f64; len / h];
    for n in 0..(bins.len() * h - delay) {
        #[allow(clippy::needless_range_loop)] // channel は x の列だけを選ぶ。
        for channel in 0..2 {
            for phase in 0..4 {
                let y: f64 = (0..12.min(n + 1))
                    .map(|k| {
                        let c = if phase < 2 {
                            N1855_BS1770_HALF[phase][k]
                        } else {
                            N1855_BS1770_HALF[3 - phase][11 - k]
                        };
                        c * x[n - k][channel]
                    })
                    .sum();
                bins[(n + delay) / h] = bins[(n + delay) / h].max(y.abs());
            }
        }
    }
    (bins, first, last)
}

// The oracle's S and PSR columns follow B-12995: K weighting has the 48 kHz gain
// at every rate, a flat shift per rate (44.1k -0.0038 dB ... 192k +0.0325 dB).
// Only those columns moved, by that shift; the tolerances are unchanged.
//
// Above 48 kHz (BS.1770-6 Annex 1 Attachment 2) S is read through a low-pass above 24 kHz,
// `order / 2` frames late, and the True Peak window is delayed by the same count. The rows
// whose S, TP or state moved by more than 0.00005 dB were made again with a separate Python
// calculation (which reproduces the earlier S column within 3e-10 dB), not from the product:
// the first 3 s windows and the fade-outs (delay), 96 kHz phase_quarter (a 24 kHz tone, now
// 6 dB down), 176.4 / 192 kHz phase_quarter (44.1 / 48 kHz tones leave S: no value), and the
// first window after the fade has left (only its last 1.5 ms remain, in both TP and S).
// In the last row of 88.2 / 96 kHz phase_quarter the overshoot of the abrupt end (table TP
// -13.890) is in the last 1.5 ms, outside the delayed window: the steady TP applies.
// Tolerances are unchanged.
#[test]
fn n1855_psr_boundary_oracle() {
    let mut e = None;
    let mut last = (0u32, String::new());
    let mut own = (Vec::new(), 0usize, 0usize);
    let (mut mismatches, mut compared) = (0, 0);
    let (mut edge_windows, mut edge_max, mut inner_max, mut own_max) =
        (0, 0.0_f64, 0.0_f64, 0.0_f64);
    let mut quarter_max = 0.0_f64;
    let mut onset_rows = 0;
    for line in include_str!("n1855_psr_boundary.tsv").lines().skip(1) {
        let a: Vec<_> = line.split('\t').collect();
        let rate: u32 = a[0].parse().unwrap();
        let case = a[1];
        let end: usize = a[2].parse().unwrap();
        let h = rate as usize / 10;
        let start = end - h;
        if last.0 != rate || last.1 != case {
            e = Some(MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap());
            own = n1855_bins(case, rate);
            last = (rate, case.into());
        }
        let e = e.as_mut().unwrap();
        if case == "reset" && start == rate as usize * 12 / 10 {
            e.reset();
        }
        if case == "gap" && start == rate as usize * 8 / 10 {
            e.break_psr_continuity();
        }
        let samples: Vec<_> = (start..end)
            .flat_map(|i| n1855_sample(case, rate, i))
            .collect();
        let got = e.push(&samples).unwrap().psr;
        compared += 1;
        let (Some(got), Ok(ideal), Ok(s)) = (got, a[7].parse::<f64>(), a[5].parse::<f64>()) else {
            if got.is_some() != a[7].parse::<f64>().is_ok() {
                mismatches += 1;
                println!("N1855 presence\t{rate}\t{case}\t{end}\t{}\t{got:?}", a[7]);
            }
            continue;
        };
        // 主の照合: 4 倍の決まり。端の窓も同じ 0.05 dB。
        let window = &own.0[end / h - 30..end / h];
        let four = 20. * window.iter().fold(0.0_f64, |m, v| m.max(*v)).log10() - s;
        // fs/4 の音だけは 2 つの 4 倍の利得が違う（製品の窓つき sinc 0.99618 = −0.0332 dB、
        // BS.1770 の表 1.00516 = +0.0447 dB。差 −0.0779 dB は両方の係数から計算した値）。
        // 製品は解析の真値（振幅 0.2）と 0.05 dB で照らし、表との差も −0.078 ± 0.005 dB に固定する。
        let window_first = end - 30 * h;
        let onset = (window_first..end).contains(&own.1);
        let main_ok = if case == "phase_quarter" && onset {
            // 始まりの行き過ぎで、定常の解析値が当てはまらない窓。理想の補間と 0.05 dB で照らす。
            onset_rows += 1;
            (got - ideal).abs() <= 0.05 && ((got - four) - 0.021).abs() <= 0.005
        } else if case == "phase_quarter" {
            let truth = 20. * 0.2_f64.log10() - s;
            quarter_max = quarter_max.max((got - truth).abs());
            (got - truth).abs() <= 0.05 && ((got - four) + 0.078).abs() <= 0.005
        } else {
            own_max = own_max.max((got - four).abs());
            (got - four).abs() <= 0.05
        };
        // 副の照合: 16 倍の理想の補間。音の最初か最後の標本を含む窓は 0.15 dB。
        let edge = [own.1, own.2]
            .iter()
            .any(|&n| (window_first..end).contains(&n));
        let diff = (got - ideal).abs();
        if edge {
            edge_windows += 1;
            edge_max = edge_max.max(diff);
        } else {
            inner_max = inner_max.max(diff);
        }
        if !main_ok || diff > if edge { 0.15 } else { 0.05 } {
            mismatches += 1;
            println!("N1855 mismatch\t{rate}\t{case}\t{end}\t4x={four}\tideal={ideal}\t{got}");
        }
    }
    println!(
        "N1855 rows={compared} edge_windows={edge_windows} edge_max={edge_max:.5} inner_max={inner_max:.5} fourfold_max={own_max:.5} quarter_truth_max={quarter_max:.5}"
    );
    assert!(compared >= 4000);
    assert_eq!(onset_rows, 6);
    assert_eq!(
        mismatches, 0,
        "No tolerance widening; inspect oracle and product separately"
    );
}

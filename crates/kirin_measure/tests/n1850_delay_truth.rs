//! 答えの分かる系（遅延・EQ・全通過・2 つの道）を実際の同期音に掛け、
//! 製品の遅延の読み（`PilotTake` → `delay_reading`）が言う数を表にする。
//! 系は周波数の上で正確に掛けるので、端数の遅延も作れる。
//! `KIRIN_C1_SECTIONS` に区間の係数の CSV を渡すと、その系も加える。
use kirin_measure::measure_probe_delay::{
    delay_reading, estimate_pilot_delay, DelayReading, PilotTake,
};
use kirin_measure::measure_probe_gate::Route;
use kirin_measure::measure_probe_signal::{Probe, ProbePlan};
use rustfft::FftPlanner;
use std::f64::consts::TAU;

#[path = "n1850/systems.rs"]
mod systems;
use systems::{allpass, check_sections, delay, eq, systems, two_paths, Response, Section, BASE, C};

const SIZE: usize = 1 << 17;

fn apply(pilot: &[f32], h: &Response, rate: f64) -> Vec<f32> {
    const N: usize = SIZE;
    let mut x = vec![C::new(0., 0.); N];
    for (to, &v) in x.iter_mut().zip(pilot) {
        to.re = f64::from(v);
    }
    let mut planner = FftPlanner::<f64>::new();
    planner.plan_fft_forward(N).process(&mut x);
    for k in 0..=N / 2 {
        let mut value = h(k as f64 * rate / N as f64);
        if k == 0 || k == N / 2 {
            value.im = 0.;
        }
        x[k] *= value;
        if k != 0 && k != N / 2 {
            x[N - k] = x[k].conj();
        }
    }
    planner.plan_fft_inverse(N).process(&mut x);
    x[..pilot.len() + 8_192]
        .iter()
        .map(|v| (v.re / N as f64) as f32)
        .collect()
}

/// 独立に計算する量。同期音の力 |P(f)|² で重みを付けた系全体（最小位相の分を含む）の
/// 相互相関 |Σ |P|² H(f) e^(j2πft/fs)| が最大になる t（標本）。`near` の前後 2 標本を探す。
fn overlap(pilot: &[f32], h: &Response, rate: f64, near: f64) -> f64 {
    let mut p = vec![C::new(0., 0.); SIZE];
    for (to, &v) in p.iter_mut().zip(pilot) {
        to.re = f64::from(v);
    }
    FftPlanner::<f64>::new()
        .plan_fft_forward(SIZE)
        .process(&mut p);
    let bins: Vec<(f64, C)> = (1..SIZE / 2)
        .map(|k| {
            let f = k as f64 * rate / SIZE as f64;
            (TAU * f / rate, h(f) * p[k].norm_sqr())
        })
        .collect();
    let score = |t: f64| {
        let turned = |&(w, v): &(f64, C)| v.re * (w * t).cos() - v.im * (w * t).sin();
        bins.iter().map(turned).sum::<f64>().abs()
    };
    // 0.05 標本ずつ探して、山の周りを 3 分探索で詰める。
    let coarse = (0..=80)
        .map(|i| near - 2. + f64::from(i) * 0.05)
        .max_by(|&a, &b| score(a).total_cmp(&score(b)))
        .unwrap();
    let (mut a, mut b) = (coarse - 0.05, coarse + 0.05);
    for _ in 0..30 {
        let (x, y) = (a + (b - a) / 3., b - (b - a) / 3.);
        if score(x) < score(y) {
            a = x;
        } else {
            b = y;
        }
    }
    (a + b) / 2.
}

/// 200〜12,800 Hz の群遅延の平均（標本）。系の式だけから出し、製品の読みを使わない。
/// 1 つ目は対数の周波数で等しい重み、2 つ目は同期音と系を通った力の重み。
fn band_delay(pilot: &[f32], h: &Response, rate: f64) -> [f64; 2] {
    let group = |hz: f64| {
        let turn = h(hz + 0.05) * h(hz - 0.05).conj();
        -turn.arg() / (TAU * 0.1) * rate
    };
    let points = (0..2_000).map(|i| 200. * 64f64.powf(f64::from(i) / 1_999.));
    let flat = points.map(group).sum::<f64>() / 2_000.;
    let mut p = vec![C::new(0., 0.); SIZE];
    for (to, &v) in p.iter_mut().zip(pilot) {
        to.re = f64::from(v);
    }
    FftPlanner::<f64>::new()
        .plan_fft_forward(SIZE)
        .process(&mut p);
    let (mut sum, mut total) = (0., 0.);
    for (k, bin) in p.iter().enumerate().take(SIZE / 2) {
        let hz = k as f64 * rate / SIZE as f64;
        if (200. ..=12_800.).contains(&hz) {
            let weight = (bin * h(hz)).norm_sqr();
            sum += weight * group(hz);
            total += weight;
        }
    }
    [flat, sum / total]
}

fn pilot(rate: u32) -> Vec<f32> {
    let table = ProbePlan {
        rate_hz: rate,
        seed: 0,
        sync_peak_dbfs: Some(-60.),
        probe: Probe::Sine {
            hz: 1_000.,
            frames: rate / 10,
            peak_dbfs: -18.,
        },
    }
    .build_offline()
    .unwrap();
    table.samples()[..table.sync_frames()].to_vec()
}

/// 系を通した戻り音と、製品と同じ 3 回の読み。
fn read(pilot: &[f32], h: &Response, rate: u32) -> (Vec<f32>, Result<DelayReading, String>) {
    let y = apply(pilot, h, f64::from(rate));
    let route = Route {
        plan: 1,
        prepare_epoch: 1,
        exact_pair: 1,
    };
    let take = |k| PilotTake::from_capture(route, k, rate, pilot, &y, 4_088);
    let reading = match (take(1), take(2), take(3)) {
        (Ok(a), Ok(b), Ok(c)) => delay_reading([a, b, c]).map_err(|e| format!("{e:?}")),
        (a, _, _) => Err(format!("take {:?}", a.err())),
    };
    (y, reading)
}

/// 1 つの数を言う時、その数は「同期音がいちばん重なる位置」であり、後ろに何も
/// 足さない系の遅延（最小位相の EQ なら 0）とは限らない。2 つの同じ強さの到達や
/// 帯域で大きく違う系では 1 つの数を言わない。
#[test]
fn one_delay_number_says_decimals_only_where_they_are_proven() {
    let us = 1.0e-6;
    for rate in [44_100_u32, 48_000, 96_000] {
        let fs = f64::from(rate);
        let pilot = pilot(rate);
        let late = |h: Response| -> Response {
            let base = delay(BASE / fs);
            Box::new(move |f| h(f) * base(f))
        };
        let single = |h: &Response| {
            let reading = read(&pilot, h, rate).1.ok()?;
            Some((reading.single()?, reading.fraction_held))
        };
        // ただの遅延は、端数まで言える。
        for samples in [0., 0.3, 0.5, 0.7, 1., 64.3, 150. * us * fs] {
            let (v, held) = single(&(Box::new(delay(samples / fs)) as Response)).unwrap();
            assert!(
                held && (v - samples).abs() < 0.005,
                "{rate} {samples} {v} {held}"
            );
        }
        // 帯の中の遅れがそろわない高域の棚は、整数の標本だけを言う。
        let shelf = late(Box::new(eq(vec![Section(2, 8_000., 0.707, -12., 1.)], 0.)));
        let (v, held) = single(&shelf).unwrap();
        assert!(!held && (v.round() - BASE).abs() <= 1., "{rate} {v} {held}");
        // 大きさが平らでない道は、帯の読みがそろっていても端数を言わない。位相が直線の
        // EQ と、20 us の 2 つの道（読みは 100.3〜100.9 にそろい、足した遅延は 100）。
        let flat_only: [Response; 3] = [
            Box::new(two_paths(0.5, 20. * us)),
            Box::new(two_paths(0.95, 20. * us)),
            Box::new(|f| C::new(eq(vec![Section(0, 1_000., 1., 6., 1.)], 0.)(f).norm(), 0.)),
        ];
        for h in flat_only {
            let (v, held) = single(&late(h)).unwrap();
            assert!(!held, "{rate} {v}");
        }
        // 一定の音量の変化は端数を止めない。
        let quiet = delay(64.3 / fs);
        let (v, held) = single(&(Box::new(move |f| quiet(f) * 0.5) as Response)).unwrap();
        assert!(held && (v - 64.3).abs() < 0.005, "{rate} {v} {held}");
        // 3 つの帯がそろっていても、言う数と違う時は端数を言わない。96 kHz で帯より上の
        // 21 kHz を持ち上げると、帯は 99.28、言う数は 99.85 標本になる。
        if rate == 96_000 {
            let peak = late(Box::new(eq(vec![Section(0, 21_000., 1.5, 12., 1.)], 0.)));
            let (v, held) = single(&peak).unwrap();
            let band = band_delay(&pilot, &peak, fs)[0];
            assert!((v - band).abs() > 0.5 && !held, "{v} {band} {held}");
        }
        // 端数まで言う数は、系の式から出した主な帯の遅れに合う。
        for g in [0.3, 0.9, 1.4, 10.] {
            let h = late(Box::new(two_paths(g, 20. * us)));
            let Some((v, held)) = single(&h) else {
                continue;
            };
            let truth = band_delay(&pilot, &h, fs)[0];
            assert!(!held || (v - truth).abs() < 0.1, "{rate} {g} {v} {truth}");
            // 言う整数は、先の道から後の道までの間に収まる。
            let late_path = BASE + (20. * us * fs).ceil();
            assert!((BASE..=late_path).contains(&v.round()), "{rate} {g} {v}");
        }
        for h in [
            Box::new(two_paths(1.0, 500. * us)) as Response,
            Box::new(two_paths(0.9, 500. * us)),
            Box::new(allpass(1_000., 0.707)),
            Box::new(allpass(5_000., 0.707)),
        ] {
            assert!(single(&late(h)).is_none(), "{rate}");
        }
    }
}

/// The same EQ with no samples ahead of it, as a chain without latency is.
#[test]
fn an_equaliser_with_nothing_ahead_of_it_is_still_read() {
    let (mut wrong, mut cases) = (Vec::new(), 0);
    for rate in [44_100_u32, 48_000, 96_000] {
        let pilot = pilot(rate);
        for s in systems(f64::from(rate)) {
            if !s.name.ends_with("_base0") {
                continue;
            }
            assert_eq!(s.base, 0.);
            cases += 1;
            match read(&pilot, &s.h, rate).1 {
                // A cut of the highs does arrive late, by under 100 us.
                Ok(r) if (0. ..f64::from(rate) * 100.0e-6).contains(&r.middle) => {}
                said => wrong.push(format!("{rate} {}: {said:?}", s.name)),
            }
        }
    }
    assert_eq!(cases, 15);
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}

#[test]
#[ignore = "delay truth table"]
fn n1850_delay_truth_table() {
    if let (Ok(a), Ok(b)) = (
        std::env::var("KIRIN_C1_SECTIONS"),
        std::env::var("KIRIN_C1_VALUES"),
    ) {
        check_sections(&a, &b);
    }
    println!("ROW\tsystem\tfs\ttau\tfirst\tsingle\tmiddle\tlow\thigh\tflags\tband_low\tband_high\tpeak\tverdict\toverlap\tband_gd\tband_gd_weighted\tsaid\tsaid_off");
    for rate in [44_100u32, 48_000, 96_000] {
        let fs = f64::from(rate);
        let pilot = pilot(rate);
        for s in systems(fs) {
            let base = s.base / fs;
            let h = s.h;
            let shifted: Response = Box::new(move |f| h(f) * delay(base)(f));
            let (y, reading) = read(&pilot, &shifted, rate);
            let tau = s.tau.map(|t| s.base + t * fs);
            let first = s.base + s.first * fs;
            let number = |v: Option<f64>| v.map_or("-".into(), |v| format!("{v:.3}"));
            let one = estimate_pilot_delay(&pilot, &y, rate, 4_088).ok();
            let band = one.and_then(|p| p.frequency_range);
            let (single, middle, low, high, flags) = match &reading {
                Ok(r) => (
                    r.single(),
                    Some(r.middle),
                    Some(r.low),
                    Some(r.high),
                    format!(
                        "two={} vary={} unread={}",
                        u8::from(r.two_arrivals),
                        u8::from(r.frequency_varying),
                        u8::from(r.frequency_unread)
                    ),
                ),
                Err(e) => (None, None, None, None, e.clone()),
            };
            let near = |a: f64, b: f64| (a - b).abs() <= 0.5;
            let verdict = match (single, low, high) {
                (Some(v), _, _) => match (tau.is_some_and(|t| near(v, t)), near(v, first)) {
                    (true, true) => "ok",
                    (true, false) => "ok_tau_only",
                    (false, true) => "ok_first_only",
                    (false, false) => "WRONG_SINGLE",
                },
                (None, Some(l), Some(h)) if tau.is_some_and(|t| l <= t + 0.5 && t <= h + 0.5) => {
                    "range_holds"
                }
                _ => "not_said",
            };
            let over = single.map(|v| overlap(&pilot, &shifted, fs, v));
            let band_gd = band_delay(&pilot, &shifted, fs);
            // 画面が言う数。端数を確かめられない 1 つの数は整数の標本にする。
            let whole = reading.as_ref().is_ok_and(|r| !r.fraction_held);
            let said = single.map(|v| {
                if whole {
                    format!("about {:.0}", v.round())
                } else {
                    format!("{v:.2}")
                }
            });
            let said_off = single.map(|v| {
                let v = if whole { v.round() } else { v };
                let to_tau = tau.map_or(f64::INFINITY, |t| (v - t).abs());
                to_tau.min((v - first).abs())
            });
            println!(
                "ROW\t{}\t{rate}\t{}\t{first:.3}\t{}\t{}\t{}\t{}\t{flags}\t{}\t{}\t{}\t{verdict}\t{}\t{}\t{}\t{}\t{}",
                s.name,
                number(tau),
                number(single),
                number(middle),
                number(low),
                number(high),
                number(band.map(|b| b[0])),
                number(band.map(|b| b[1])),
                number(one.map(|p| p.normalized_peak)),
                number(over),
                number(Some(band_gd[0])),
                number(Some(band_gd[1])),
                said.unwrap_or_else(|| "-".into()),
                number(said_off),
            );
        }
    }
}

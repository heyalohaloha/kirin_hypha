use kirin_measure::{
    measure_export::{Plan, SignalKind, Source, Wrapper},
    measure_offline::harmonics::Repeatability,
    measure_probe_response::{
        log_sweep::{inverse_floor, repeated_orders_with_floor, Outside, Separated, FREQ},
        QualifiedSweepObservation, QuietFloor, SweepNoiseFloor,
    },
    measure_result_owner::{MeasureResultOwner, MeasureRunContext},
};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    num::NonZeroU64,
    path::PathBuf,
};
fn source(i: usize, rate: u32, level: i32) -> f64 {
    let t = i as f64;
    let fs = f64::from(rate);
    let n = (1usize << 17) as f64;
    let l = (n - 1.) / (0.45 * fs / 10.).ln();
    let fade = (t.min(n - 1. - t) / (0.01 * fs)).clamp(0., 1.);
    10_f64.powf(f64::from(level) / 20.) * (1. - (std::f64::consts::PI * fade).cos()) / 2.
        * (std::f64::consts::TAU * 10. * l / fs * (t / l).exp_m1()).sin()
}
fn transform(name: &str, x: f64, a: f64) -> Option<f64> {
    if name.contains("EQ") || name.contains("HP") {
        return Some(x.clamp(-0.15, 0.15));
    }
    let v = if let Some(k) = name.strip_prefix("tanh") {
        let k = k.parse::<f64>().ok()?;
        (k * x).tanh() / k
    } else if let Some(k) = name.strip_prefix("asym") {
        let k = k.parse::<f64>().ok()?;
        ((k * (x + 0.15)).tanh() - (k * 0.15).tanh()) / k
    } else {
        match name {
            "clip" => x.clamp(-0.15, 0.15),
            "oneclip" => x.min(0.15),
            "half" => x.max(0.),
            "q16" | "q12" | "q3" => {
                let b = name[1..].parse::<i32>().ok()?;
                let k = 2_f64.powi(b - 1);
                (x * k).round_ties_even() / k
            }
            "h2_70" => x + 2. * 10_f64.powf(-70. / 20.) / a * x * x,
            "h3_80" => x + 4. * 10_f64.powf(-80. / 20.) / (a * a) * x * x * x,
            "polarity" => -x,
            "gain6" => 10_f64.powf(-6. / 20.) * x,
            "cubic" => x + 0.3 * x * x * x,
            "softclip" => x / (1. + x.abs()),
            "identity" | "delay512" => x,
            _ => return None,
        }
    };
    Some(v)
}
fn filter(name: &str, rate: u32, input: &mut [f64]) {
    if !name.contains("EQ") && !name.contains("HP") {
        return;
    }
    let hz = if name.contains("HP") { 500. } else { 2500. };
    let k = (std::f64::consts::PI * hz / f64::from(rate)).tan();
    let a = (1. - k) / (1. + k);
    let b = if name.contains("HP") {
        1. / (1. + k)
    } else {
        k / (1. + k)
    };
    let mode = if name.contains("HP") { -1. } else { 1. };
    let (mut prev, mut y) = (0., 0.);
    for x in input {
        let v = *x;
        y = b * (v + mode * prev) + a * y;
        prev = v;
        *x = y;
    }
}
// Synthetic pilot delay witness through actual product estimator. This is a
// test-only one-clock route, not a real host receipt or calibration.
fn synthetic_pilots(rate: u32, level: i32, lag: f64) -> Option<([f64; 3], f64, Vec<f32>)> {
    use kirin_measure::measure_probe_delay::{
        clock_trend::{classify, Trend},
        same_path_takes, PilotTake,
    };
    use kirin_measure::measure_probe_gate::Route;
    use kirin_measure::measure_probe_signal::{Probe, ProbePlan};
    use std::f64::consts::PI;
    let table = ProbePlan {
        rate_hz: rate,
        seed: 0,
        sync_peak_dbfs: Some(-60.),
        probe: Probe::Sweep {
            peak_dbfs: f64::from(level),
        },
    }
    .build_offline()
    .ok()?;
    let ref_pilot = &table.samples()[..table.sync_frames()];
    let ret = (0..ref_pilot.len() + 512)
        .map(|i| {
            let t = i as f64 - lag;
            let center = t.floor() as isize;
            let mut v = 0.;
            for k in center - 32..=center + 32 {
                if k < 0 || k as usize >= ref_pilot.len() {
                    continue;
                }
                let d = t - k as f64;
                if d.abs() > 32. {
                    continue;
                }
                let sinc = if d.abs() < 1e-15 {
                    1.
                } else {
                    (PI * d).sin() / (PI * d)
                };
                v += f64::from(ref_pilot[k as usize]) * sinc * (0.5 + 0.5 * (PI * d / 32.).cos());
            }
            v as f32
        })
        .collect::<Vec<_>>();
    let route = Route {
        plan: 1,
        prepare_epoch: 1,
        exact_pair: 1,
    };
    let takes =
        [1, 2, 3].map(|id| PilotTake::from_capture(route, id, rate, ref_pilot, &ret, 512).ok());
    let [Some(a), Some(b), Some(c)] = takes else {
        return None;
    };
    let lags = [a, b, c].map(PilotTake::lag_samples);
    if classify(&[
        (0, lags[0]),
        (rate as i64 * 4, lags[1]),
        (rate as i64 * 8, lags[2]),
    ]) != Trend::Stable
    {
        return None;
    }
    let common = same_path_takes([a, b, c]).ok()?;
    Some((
        lags,
        common,
        table.samples()[table.sync_frames()..].to_vec(),
    ))
}
#[test]
#[ignore = "explicit independently generated N1826 capture; one rate/level/recipe/kind partition"]
fn sweep_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let level: i32 = env::var("KIRIN_N1835_LEVEL").unwrap().parse().unwrap();
    let kind = env::var("KIRIN_N1835_SWEEP_KIND").unwrap();
    let delay: f64 = env::var("KIRIN_N1835_DELAY").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let path = env::var_os("KIRIN_N1835_SWEEP_TSV").unwrap();
    let pcm = |name: &str| -> Vec<f32> {
        let raw = fs::read(dir.join(name)).unwrap();
        assert_eq!(raw.len() % 4, 0);
        raw.as_chunks::<4>()
            .0
            .iter()
            .map(|p| f32::from_le_bytes(*p))
            .collect()
    };
    let pre = pcm("pre.f32");
    assert_eq!(pre.len(), 1 << 17);
    let mut diff = 0_f64;
    for (i, &p) in pre.iter().enumerate() {
        diff = diff.max((source(i, rate, level) - f64::from(p)).abs());
    }
    assert!(diff <= 1e-6);
    let posts = [1, 2, 3].map(|i| pcm(&format!("post{i}.f32")));
    let quiet = [1, 2, 3].map(|i| pcm(&format!("quiet{i}.f32")));
    let gain = 10_f64.powf(f64::from(level) / 20.);
    let cross_language =
        matches!(kind.as_str(), "base" | "-100" | "-80") && transform(&recipe, 0., gain).is_some();
    if cross_language {
        let mut expected: Vec<_> = (0..pre.len()).map(|i| source(i, rate, level)).collect();
        if recipe.starts_with("pre") {
            filter(&recipe, rate, &mut expected);
        }
        expected
            .iter_mut()
            .for_each(|x| *x = transform(&recipe, *x, gain).unwrap());
        if recipe.starts_with("post") {
            filter(&recipe, rate, &mut expected);
        }
        for (take, p) in posts.iter().enumerate() {
            let noise = kind.parse::<i32>().ok();
            let mut random = super::noise::Noise::new(
                1946000
                    + u64::from(rate) * 7
                    + take as u64 * 17
                    + u64::from(noise.unwrap_or(0).unsigned_abs()),
            );
            for (i, &sample) in p.iter().enumerate() {
                let v = expected[i]
                    + noise.map_or(0., |db| {
                        random.gaussian() * 10_f64.powf(f64::from(db) / 20.)
                    });
                assert!((v - f64::from(sample)).abs() <= 1e-6);
            }
        }
    }
    for p in &posts {
        assert_eq!(p.len(), pre.len());
    }
    let q = quiet.each_ref().map(|x| {
        if x.iter().all(|v| *v == 0.) {
            QuietFloor::VerifiedZero
        } else {
            let power = x.iter().map(|v| f64::from(*v).powi(2)).sum::<f64>() / x.len() as f64;
            QuietFloor::Measured((power / pre.len() as f64).sqrt())
        }
    });
    let floor = SweepNoiseFloor::from_quiet(q.map(|v| [QuietFloor::VerifiedZero, v])).unwrap();
    let ticket = MeasureResultOwner::new()
        .unwrap()
        .begin(MeasureRunContext {
            project_hash: "n1835-test-only".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: rate,
            buffer_frames: 512,
            source: Source::Signal,
            plan: Plan {
                id: "safety-17".into(),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![-60.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: u64::from(rate) / 5,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        })
        .unwrap();
    let mut domain_qualified = kind != "phase" && kind != "hidden";
    let mut after = pcm("after.f32");
    let mut source_exact = pre.clone();
    let mut aligned = posts.clone();
    let mut lags = [0.; 3];
    let mut common_lag = 0.;
    let synthetic_alignment = kind == "hidden" || kind == "phase";
    if synthetic_alignment {
        let known = 128.
            + if kind == "phase" {
                delay
            } else if recipe == "delay_half" {
                0.5
            } else {
                0.
            };
        if let Some((l, c, issued)) = synthetic_pilots(rate, level, known) {
            let py = pcm("issued-body.f32");
            let equivalent = issued.len() == py.len()
                && issued.iter().zip(&py).all(|(&a, &b)| (a - b).abs() <= 2e-7);
            let raw = pcm("raw_post.f32");
            // Known delay is independent of the estimator; no route proof is
            // manufactured when the synthetic pilot admission or cut fails.
            if equivalent && (c - known).abs() <= 0.05 {
                let start = kirin_measure::measure_probe_delay::split_lag(c).0 as usize;
                let end = start + issued.len();
                if end + rate as usize / 10 <= raw.len() {
                    aligned = [
                        raw[start..end].to_vec(),
                        raw[start..end].to_vec(),
                        raw[start..end].to_vec(),
                    ];
                    after = raw[end..end + rate as usize / 10].to_vec();
                    source_exact = issued;
                    lags = l;
                    common_lag = c;
                    domain_qualified = true;
                }
            }
        }
    }
    let read = if domain_qualified {
        let tolerance = inverse_floor(&source_exact, rate, floor);
        let make = |i: usize| -> Option<Separated> {
            let observed = QualifiedSweepObservation::from_aligned_capture(
                ticket,
                NonZeroU64::new(i as u64 + 1).unwrap(),
                &source_exact,
                &aligned[i],
                rate,
                lags[i],
                floor,
            )
            .ok()?
            .on_path(common_lag);
            Separated::from_measured(&observed, rate, tolerance?)?.with_reference(
                &source_exact,
                floor,
                Outside {
                    after: &after,
                    quiet: &quiet[i],
                },
            )
        };
        match [make(0), make(1), make(2)] {
            [Some(a), Some(b), Some(c)] => repeated_orders_with_floor(&[a, b, c]),
            _ => None,
        }
    } else {
        None
    };
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tlevel\trecipe\tfreq\tharmonic\ttruth\texpected_state\tkind\tdelay\tactual\tbits\tactual_state\tstatus").unwrap();
    let mut rows = 0;
    let mut failed = 0;
    let mut unresolved = 0;
    for line in BufReader::new(fs::File::open(path).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        if c[0].parse::<u32>().unwrap() != rate
            || c[1].parse::<i32>().unwrap() != level
            || c[2] != recipe
        {
            continue;
        }
        let (f, order, truth, state) = if c.len() == 17 {
            if c[3] != kind {
                continue;
            }
            (c[4], c[5], c[6], c[7])
        } else if kind == "phase" {
            if c[3].parse::<f64>().unwrap() != delay {
                continue;
            }
            (c[4], c[5], c[6], c[10])
        } else {
            (c[3], c[4], c[5], c[8])
        };
        rows += 1;
        let hz: f64 = f.parse().unwrap();
        let idx = FREQ.iter().position(|x| *x == hz).unwrap();
        let order: usize = order.parse().unwrap();
        let actual = read
            .as_ref()
            .and_then(|v| v.rows.get(idx))
            .map(|x| x[order - 2]);
        let val = actual.and_then(|v| {
            if let Repeatability::Measured { db, .. } = v {
                Some(db)
            } else {
                None
            }
        });
        let target = truth.parse::<f64>().ok();
        let status = if synthetic_alignment && domain_qualified {
            if actual.is_none() {
                "SYNTHETIC_ALIGNMENT_ONLY"
            } else if state == "value" && val.zip(target).is_some_and(|(a, b)| (a - b).abs() <= 0.1)
                || state != "value" && val.is_none()
            {
                "SYNTHETIC_PASS"
            } else {
                "SYNTHETIC_FAIL"
            }
        } else if !domain_qualified || !cross_language {
            "UNRESOLVED"
        }
        // Independent exact synthetic native comparison, not device acceptance.
        else if (state == "value" && val.zip(target).is_some_and(|(a, b)| (a - b).abs() <= 0.1))
            || (state != "value" && val.is_none() && actual.is_some())
        {
            "PASS"
        } else {
            "FAIL"
        };
        failed += usize::from(status == "FAIL" || status == "SYNTHETIC_FAIL");
        unresolved += usize::from(status == "UNRESOLVED" || status == "SYNTHETIC_ALIGNMENT_ONLY");
        writeln!(out,"{rate}\t{level}\t{recipe}\t{hz}\t{order}\t{truth}\t{state}\t{kind}\t{delay}\t{}\t{}\t{actual:?}\t{status}",val.map(|v|format!("{v:.17e}")).unwrap_or_default(),val.map(|v|format!("{:016x}",v.to_bits())).unwrap_or_default()).unwrap();
    }
    assert_eq!(rows, 31 * 4);
    out.flush().unwrap();
    println!("SWEEP rows={rows} fail={failed} unresolved={unresolved}; synthetic_alignment={synthetic_alignment} source_and_cut={domain_qualified} lag={common_lag}");
    assert_eq!(failed + unresolved, 0);
}

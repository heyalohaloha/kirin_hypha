use kirin_measure::measure_offline::{
    imd_temporal::{analyze_three_with_range, ImdTemporal},
    intermodulation::ImdRecipe,
};
use rustfft::num_complex::Complex64 as C;
use std::{
    env,
    f64::consts::{PI, TAU},
    fs,
    io::Write,
    path::PathBuf,
};
fn point(rate: u32, case: &str, phase: u32, level: i32, i: usize) -> Option<f64> {
    let fs = f64::from(rate);
    let gain = 10_f64.powf(f64::from(level) / 20.);
    let lp = f64::from(phase) * PI / 4.;
    let hp = 0.13 * f64::from(phase);
    let ix = if case == "delay512" {
        (i + rate as usize - 512) % rate as usize
    } else {
        i
    };
    let t = ix as f64 / fs;
    let l = TAU * 60. * t + lp;
    let h = TAU * 7000. * t + hp;
    let x = gain * (0.25 * l.sin() + 0.0625 * h.sin());
    if case.starts_with("white_") {
        return Some(x);
    }
    let v = if let Some(s) = case.strip_prefix("move_") {
        let (hz, db) = s.split_once('_')?;
        let d = 0.03
            * 10_f64.powf(
                db.parse::<f64>().ok()? / 20. * (TAU * hz.parse::<f64>().ok()? * t + lp).sin(),
            );
        gain * (0.25 * l.sin() + 0.0625 * (1. + d * l.sin()) * h.sin())
    } else {
        match case {
            "identity" | "delay512" => x,
            "clip_fixed" => x.clamp(-0.22, 0.22),
            "clip_hard" => x.clamp(-0.1, 0.1),
            "quant16" => (x * 32768.).round_ties_even() / 32768.,
            "eq_fixed" => {
                let k = (PI * 2500. / fs).tan();
                let response = |hz: f64| {
                    let z = C::from_polar(1., -TAU * hz / fs);
                    k / (1. + k) * (C::new(1., 0.) + z) / (C::new(1., 0.) - (1. - k) / (1. + k) * z)
                };
                let a = response(60.);
                let b = response(7000.);
                gain * (0.25 * a.norm() * (l + a.arg()).sin()
                    + 0.0625 * b.norm() * (h + b.arg()).sin())
            }
            _ => return None,
        }
    };
    Some(v)
}
#[test]
#[ignore = "N1828 R4 exact independent physical state; one rate/case/phase/level partition"]
fn holdout_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let case = env::var("KIRIN_N1835_RECIPE").unwrap();
    let phase: u32 = env::var("KIRIN_N1835_PHASE").unwrap().parse().unwrap();
    let level: i32 = env::var("KIRIN_N1835_LEVEL").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let pcm = [1, 2, 3].map(|i| {
        let raw = fs::read(dir.join(format!("post{i}.f32"))).unwrap();
        assert_eq!(raw.len(), rate as usize * 4);
        raw.as_chunks::<4>()
            .0
            .iter()
            .map(|b| f64::from(f32::from_le_bytes(*b)))
            .collect::<Vec<_>>()
    });
    let mut diff = 0_f64;
    let cross = point(rate, &case, phase, level, 0).is_some();
    if cross {
        for (index, p) in pcm.iter().enumerate() {
            let mut random = super::noise::Noise::new(
                1928 + u64::from(rate) + index as u64 + u64::from(phase) * 10,
            );
            let rms = case
                .strip_prefix("white_")
                .and_then(|v| v.parse::<f64>().ok())
                .map(|db| 10_f64.powf(db / 20.));
            for (i, &x) in p.iter().take(4096).enumerate() {
                let y = point(rate, &case, phase, level, i).unwrap()
                    + rms.map_or(0., |r| r * random.gaussian());
                diff = diff.max((y - x).abs());
            }
        }
        assert!(diff <= 1e-6);
    }
    let (actual, range) = analyze_three_with_range(
        pcm.each_ref().map(|v| v.as_slice()),
        f64::from(rate),
        ImdRecipe::Smpte,
        0.5,
    );
    let want = if case.starts_with("move_") {
        "moved"
    } else {
        "static_no_false_moved"
    };
    let ok = if want == "moved" {
        actual == ImdTemporal::Moved
    } else {
        !matches!(actual, ImdTemporal::Moved | ImdTemporal::Varying)
    };
    let status = if !cross {
        "UNRESOLVED"
    } else if ok {
        "PASS"
    } else {
        "FAIL"
    };
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tcase\tphase\tlevel_shift_dB\ttake\texpected_state\tactual_state\tlow_bits\thigh_bits\tinput_diff\tstatus").unwrap();
    let (low, high) = range
        .map(|[l, h]| {
            (
                format!("{:016x}", l.to_bits()),
                format!("{:016x}", h.to_bits()),
            )
        })
        .unwrap_or_default();
    for take in 1..=3 {
        writeln!(out,"{rate}\t{case}\t{phase}\t{level}\t{take}\t{want}\t{actual:?}\t{low}\t{high}\t{diff:.17e}\t{status}").unwrap();
    }
    out.flush().unwrap();
    assert_eq!(status, "PASS");
}

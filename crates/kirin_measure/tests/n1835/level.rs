use kirin_measure::{
    channel_layout::{ChannelLayout, LayoutId},
    meter_session::MeterSession,
};
use sha2::{Digest, Sha256};
use std::{
    collections::BTreeMap,
    env,
    f64::consts::TAU,
    fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
pub(super) type Metrics = BTreeMap<&'static str, Option<f64>>;
fn frame(recipe: &str, t: f64) -> Option<[f64; 2]> {
    let a = 0.1 * (TAU * 1000. * t).sin();
    let v = match recipe {
        "sine100" => {
            let v = 0.1 * (TAU * 100. * t).sin();
            [v, v]
        }
        "sine1000" => [a, a],
        "sine10000" => {
            let v = 0.1 * (TAU * 10000. * t).sin();
            [v, v]
        }
        "burst" => {
            let v = if t % 1. > 0.8 { a } else { 0. };
            [v, v]
        }
        "silence_return" => {
            let v = if t < 3. { 0. } else { a };
            [v, v]
        }
        "left_only" => [a, 0.],
        "anti" => [a, -a],
        "dc" => [a + 0.01, a + 0.01],
        "very_quiet" => {
            let v = 10_f64.powf(-70. / 20.) * (TAU * 1000. * t).sin();
            [v, v]
        }
        "clip" => {
            let v = (1.4 * (TAU * 997. * t).sin()).clamp(-1., 1.);
            [v, v]
        }
        "music_like" => {
            let v = 0.04 * (TAU * 83. * t).sin() * (1. + 0.7 * (TAU * 2. * t).sin())
                + 0.05 * (TAU * 997. * t).sin()
                + 0.03 * (TAU * 3200. * t).sin() * (1. + (TAU * 0.5 * t).sin());
            [v, 0.9 * v + 0.02 * (TAU * 491. * t).sin()]
        }
        "pink" => return None, // PCG64 Gaussian/FFT recipe requires exact Python waveform; no substitute.
        _ => panic!("unknown level fixture {recipe}"),
    };
    Some(v)
}
pub(super) fn actual(rate: u32, block: usize, pcm: &[f64]) -> BTreeMap<usize, Metrics> {
    let mut s = MeterSession::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
    let mut results = BTreeMap::new();
    let max = |v: &[Option<f64>]| v.iter().flatten().copied().reduce(f64::max);
    for (sec, second) in pcm.chunks_exact(rate as usize * 2).enumerate() {
        for c in second.chunks(block * 2) {
            assert!(s.push_active(c));
        }
        let q = s.snapshot();
        let m = BTreeMap::from([
            ("VU_L", q.stereo.vu_dbfs[0]),
            ("VU_R", q.stereo.vu_dbfs[1]),
            ("PEAK", max(&q.stereo.sample_peak_dbfs)),
            ("PEAK_HOLD", max(&q.stereo.sample_peak_hold_dbfs)),
            ("TP", q.current.true_peak),
            ("MAX_TP", q.summary.max_true_peak),
            ("LUFS_M", q.current.lufs_m),
            ("LUFS_S", q.current.lufs_s),
            ("LUFS_I", q.summary.lufs_i),
            ("LRA", q.summary.lra),
            ("CREST", q.current.crest),
            ("PSR", q.current.psr),
            ("PLR", q.plr),
            ("CORR", q.stereo.correlation),
            ("MAX_M", q.max_lufs_m),
            ("MAX_S", q.maximum.lufs_s),
        ]);
        results.insert(sec + 1, m);
    }
    results
}
#[test]
#[ignore = "explicit independent N1832 oracle and one rate/recipe/block partition"]
fn level_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let block: usize = env::var("KIRIN_N1835_BLOCK").unwrap().parse().unwrap();
    assert!([32, 512, 2048].contains(&block));
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let source = PathBuf::from(env::var_os("KIRIN_N1835_LEVEL_TSV").unwrap());
    let mut results = BTreeMap::new();
    let mut hashes = BTreeMap::new();
    let mut diff = 0_f64;
    let mut cross_language = true;
    let pink = (recipe == "pink").then(|| super::level_independent::pink(rate as usize));
    for role in ["PRE", "POST"] {
        let raw = fs::read(dir.join(format!("{role}.f32"))).unwrap();
        assert_eq!(raw.len(), rate as usize * 6 * 2 * 4);
        hashes.insert(role, format!("{:x}", Sha256::digest(&raw)));
        let pcm: Vec<f64> = raw
            .as_chunks::<4>()
            .0
            .iter()
            .map(|b| f64::from(f32::from_le_bytes(*b)))
            .collect();
        assert!(pcm.iter().all(|v| v.is_finite()));
        for i in 0..4096 {
            if let Some(pair) = pink
                .as_ref()
                .map(|x| x[i].map(f64::from))
                .or_else(|| frame(&recipe, i as f64 / f64::from(rate)))
            {
                for (ch, sample) in pair.into_iter().enumerate() {
                    let pre = sample as f32;
                    let v = if role == "POST" {
                        (f64::from(pre) * 10_f64.powf(-6. / 20.)) as f32
                    } else {
                        pre
                    };
                    diff = diff.max((f64::from(v) - pcm[i * 2 + ch]).abs());
                }
            } else {
                cross_language = false;
            }
        }
        results.insert(role, actual(rate, block, &pcm));
    }
    assert!(
        diff <= 1e-6,
        "independent Rust/Python recipe mismatch {diff}"
    );
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tfixture\tblock\tsecond\trole\tmetric\tunit\texpected\tstate\tpcm_sha\tactual\tbits\ttolerance\tresult\tinput_cross_check").unwrap();
    let mut rows = 0;
    let mut failures = 0;
    let mut unresolved = 0;
    for line in BufReader::new(fs::File::open(source).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<&str> = line.split('\t').collect();
        assert_eq!(c.len(), 11);
        if c[0].parse::<u32>().unwrap() != rate
            || c[1] != recipe
            || c[2].parse::<usize>().unwrap() != block
        {
            continue;
        }
        rows += 1;
        if c[4] != "DELTA" {
            assert_eq!(c[9], hashes[c[4]], "oracle PCM SHA differs");
        }
        let sec: usize = c[3].parse().unwrap();
        let metric = c[5];
        let lookup = |role: &str| results[role][&sec].get(metric).copied().flatten();
        let measured = if c[4] == "DELTA" {
            lookup("POST").zip(lookup("PRE")).map(|(a, b)| a - b)
        } else {
            lookup(c[4])
        };
        let truth = c[7].parse::<f64>().ok();
        // Existing N1750 acceptance lines. TP interpolation for arbitrary
        // broadband and LRA short programme are different independent contracts;
        // report actual rather than incorrectly apply a tolerance.
        let tol = match metric {
            "VU_L" | "VU_R" | "LUFS_M" | "LUFS_S" | "LUFS_I" | "CREST" | "MAX_M" => Some(0.1),
            "PSR" => Some(0.05),
            "PEAK" | "PEAK_HOLD" | "CORR" => Some(0.01),
            "LRA" => Some(1.),
            _ => None,
        };
        let status = if !cross_language || tol.is_none() {
            "UNRESOLVED"
        } else if truth.is_none()
            && measured.is_none()
            && c[4] != "DELTA"
            && matches!(metric, "LUFS_M" | "LUFS_S" | "LUFS_I" | "PSR" | "MAX_M")
        {
            "PASS"
        } else if truth.is_none() {
            "UNRESOLVED"
        } else if measured
            .zip(truth)
            .zip(tol)
            .is_some_and(|((v, w), e)| v.is_finite() && (v - w).abs() <= e)
        {
            "PASS"
        } else {
            "FAIL"
        };
        failures += usize::from(status == "FAIL");
        unresolved += usize::from(status == "UNRESOLVED");
        let text = measured.map(|v| format!("{v:.17e}")).unwrap_or_default();
        let bits = measured
            .map(|v| format!("{:016x}", v.to_bits()))
            .unwrap_or_default();
        let tolerance = tol.map(|v| v.to_string()).unwrap_or_default();
        writeln!(
            out,
            "{}\t{text}\t{bits}\t{tolerance}\t{status}\t{}",
            c[..10].join("\t"),
            if cross_language {
                format!("{diff:.17e}")
            } else {
                "exact Python PCM only".into()
            }
        )
        .unwrap();
    }
    assert_eq!(rows, 6 * 3 * 19);
    out.flush().unwrap();
    println!("LEVEL rows={rows} failures={failures} unresolved={unresolved}");
    assert_eq!(
        failures + unresolved,
        0,
        "actual TSV retained; unresolved is not pass"
    );
}

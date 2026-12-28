//! Test-only N1835 FOLD, independent oracle uses the 1s tone, not silence.
use kirin_measure::measure_offline::{aliasing::analyze_folds_above_pre, harmonics::Level};
use sha2::{Digest, Sha256};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
#[test]
#[ignore = "explicit one-second FOLD oracle case; native supervisor only"]
fn n1835_fold_native() {
    let rate: usize = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let level: i32 = env::var("KIRIN_N1835_LEVEL").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let hz: usize = env::var("KIRIN_N1835_FREQUENCY").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let path = env::var_os("KIRIN_N1835_FOLD_TSV").unwrap();
    let raw = fs::read(dir.join("fold.f32")).unwrap();
    let hash = format!("{:x}", Sha256::digest(&raw));
    let a = (rate * 15 + 50) / 100;
    let b = (rate + 5) / 10;
    assert_eq!(raw.len(), (a + rate + b) * 8);
    let pcm = raw
        .as_chunks::<4>()
        .0
        .iter()
        .map(|x| f64::from(f32::from_le_bytes(*x)))
        .collect::<Vec<_>>();
    assert!(pcm[..a * 2]
        .iter()
        .chain(&pcm[(a + rate) * 2..])
        .all(|x| *x == 0.));
    let (x, y): (Vec<f64>, Vec<f64>) = pcm[a * 2..(a + rate) * 2]
        .as_chunks::<2>()
        .0
        .iter()
        .map(|q| (q[0], q[1]))
        .unzip();
    let result = analyze_folds_above_pre(&x, &y, rate as f64, hz, 10).ok();
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\tlevel\trecipe\tfrequency\torder\tstate\tactual\tbits\tstatus"
    )
    .unwrap();
    let mut n = 0;
    let mut bad = 0;
    for line in BufReader::new(fs::File::open(path).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 13);
        if c[0].parse::<usize>().unwrap() != rate
            || c[1].parse::<i32>().unwrap() != level
            || c[2] != recipe
            || c[3].parse::<usize>().unwrap() != hz
        {
            continue;
        }
        assert_eq!(c[12], hash);
        n += 1;
        let order: usize = c[4].parse().unwrap();
        let state = c[10];
        let read = result
            .as_ref()
            .and_then(|r| r.folds.iter().find(|f| f.order == order));
        let actual = read.and_then(|r| {
            if let Level::ObservedDb(v) = r.relative_db {
                Some(v)
            } else {
                None
            }
        });
        let status = match state {
            "not_fold" if result.is_some() && read.is_none() => "PASS",
            "nonunique" if read.is_some_and(|r| r.relative_db == Level::OutOfRange) => "PASS",
            "independent_value"
                if actual
                    .zip(c[11].parse::<f64>().ok())
                    .is_some_and(|(v, e)| (v - e).abs() <= 0.1) =>
            {
                "PASS"
            }
            // The independent floor is a finite-file observation, not the product noise limit.
            "below_floor" | "missing_fundamental" if actual.is_none() => "UNRESOLVED",
            _ => "FAIL",
        };
        bad += usize::from(status == "FAIL");
        writeln!(
            out,
            "{rate}\t{level}\t{recipe}\t{hz}\t{order}\t{state}\t{}\t{}\t{status}",
            actual.map(|v| format!("{v:.17e}")).unwrap_or_default(),
            actual
                .map(|v| format!("{:016x}", v.to_bits()))
                .unwrap_or_default()
        )
        .unwrap();
    }
    assert_eq!(n, 9);
    assert_eq!(bad, 0);
}

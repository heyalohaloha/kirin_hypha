//! Finite three-capture harmonic observation in an isolated test. Does not
//! authenticate a real host, and does not pass simulated IDs to production.
use kirin_measure::measure_offline::{
    harmonic_temporal::{evidence, evidence_verdict},
    harmonics::{analyze_captured_tone, repeatability, Level, Repeatability},
};
use sha2::{Digest, Sha256};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
fn read(p: PathBuf) -> Vec<f32> {
    fs::read(p)
        .unwrap()
        .as_chunks::<4>()
        .0
        .iter()
        .map(|b| f32::from_le_bytes(*b))
        .collect()
}
fn hash(v: &[f32]) -> String {
    format!(
        "{:x}",
        Sha256::digest(v.iter().flat_map(|x| x.to_le_bytes()).collect::<Vec<_>>())
    )
}
fn as64(v: &[f32]) -> Vec<f64> {
    v.iter().map(|x| f64::from(*x)).collect()
}
#[test]
#[ignore = "explicit N1836 H18 oracle; synthetic native math only"]
fn n1836_h18_native() {
    let rate: u32 = env::var("KIRIN_N1836_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1836_RECIPE").unwrap();
    let variant = env::var("KIRIN_N1836_VARIANT").unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1836_PCM").unwrap());
    let input = env::var_os("KIRIN_N1836_H18_TSV").unwrap();
    let mut out = fs::File::create(env::var_os("KIRIN_N1836_OUTPUT").unwrap()).unwrap();
    let pre = read(dir.join("pre.f32"));
    assert_eq!(pre.len(), 65536);
    let raw: [Vec<f32>; 3] = std::array::from_fn(|i| read(dir.join(format!("post{i}.f32"))));
    let delay = match variant.as_str() {
        "delay512" => 512,
        "delay48000" => 48000,
        _ => 0,
    };
    let post: [&[f32]; 3] = std::array::from_fn(|i| {
        assert_eq!(raw[i].len(), 65536 + delay);
        assert!(raw[i][..delay].iter().all(|x| *x == 0.));
        &raw[i][delay..]
    });
    let ph = hash(&pre);
    let yh = post.map(hash);
    let x = as64(&pre);
    let ys = post.map(as64);
    let bin = (1000. * 65536. / f64::from(rate)).round() as usize;
    let result = ys
        .each_ref()
        .map(|y| analyze_captured_tone(&x, y, None, f64::from(rate), bin).ok());
    let times = ys
        .each_ref()
        .map(|y| evidence(y, f64::from(rate), bin as f64 * f64::from(rate) / 65536.));
    let temporal = match times {
        [Some(a), Some(b), Some(c)] => format!("{:?}", evidence_verdict([a, b, c])),
        _ => "Insufficient".into(),
    };
    writeln!(out,"rate\tvariant\trecipe\torder\texpected_state\texpected\tactual_state\tactual\tactual_low\tactual_high\ttemporal\tstatus").unwrap();
    let (mut n, mut bad) = (0, 0);
    for line in BufReader::new(fs::File::open(input).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 19);
        if c[0].parse::<u32>().unwrap() != rate || c[1] != variant || c[2] != recipe {
            continue;
        }
        n += 1;
        assert_eq!(c[15], ph);
        for (i, h) in yh.iter().enumerate() {
            assert_eq!(c[16 + i], h);
        }
        let levels = result.each_ref().map(|r| {
            r.as_ref().map(|r| {
                if c[6] == "THD" {
                    r.thd_db
                } else {
                    let h = c[6].parse::<usize>().unwrap();
                    r.harmonics
                        .iter()
                        .find(|k| k.order == h)
                        .map(|k| k.post_dbc)
                        .unwrap_or(Level::OutOfRange)
                }
            })
        });
        let ans = repeatability(levels);
        let (state, v, lo, hi) = match ans {
            Repeatability::Measured { db, spread_db: _ } => ("measured", Some(db), None, None),
            Repeatability::Varying { min_db, max_db } => {
                ("varying", None, Some(min_db), Some(max_db))
            }
            Repeatability::BelowFloor => ("below_floor", None, None, None),
            Repeatability::OutOfRange => ("out_of_range", None, None, None),
            Repeatability::NotMeasured => ("not_measured", None, None, None),
        };
        let expected = c[8].parse::<f64>().ok();
        let eq = |a: Option<f64>, b: Option<f64>| {
            a.zip(b).is_some_and(|(u, v)| (u - v).abs() <= 0.1) || a.is_none() && b.is_none()
        };
        let ok = state == c[7]
            && eq(expected, v)
            && (state != "varying" || eq(lo, c[9].parse().ok()) && eq(hi, c[10].parse().ok()));
        bad += usize::from(!ok);
        writeln!(
            out,
            "{rate}\t{variant}\t{recipe}\t{}\t{}\t{}\t{state}\t{}\t{}\t{}\t{temporal}\t{}",
            c[6],
            c[7],
            c[8],
            v.map(|v| v.to_string()).unwrap_or_default(),
            lo.map(|v| v.to_string()).unwrap_or_default(),
            hi.map(|v| v.to_string()).unwrap_or_default(),
            if ok { "PASS_RAW_ONLY" } else { "FAIL" }
        )
        .unwrap();
    }
    assert_eq!(n, 18);
    assert_eq!(bad, 0);
}

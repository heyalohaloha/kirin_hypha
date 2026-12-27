//! Isolated candidate for supervisor H754 integrated source. Fixture generator
//! supplies full margins and independent captures. No host receipt claim.
use kirin_measure::measure_offline::{
    aliasing::analyze_folds_above_pre,
    fold_repeat::{compare, maximum, uncertainty, FoldDwell, FoldRepeat},
    harmonics::Level,
};
use sha2::{Digest, Sha256};
fn sha(v: &[f64]) -> String {
    let b: Vec<u8> = v.iter().flat_map(|x| (*x as f32).to_le_bytes()).collect();
    format!("{:x}", Sha256::digest(b))
}
use std::{env, fs, path::Path};
fn load(p: &Path) -> Vec<f64> {
    let b = fs::read(p).unwrap();
    assert_eq!(b.len() % 4, 0);
    b.as_chunks::<4>()
        .0
        .iter()
        .map(|x| f32::from_le_bytes(*x) as f64)
        .collect()
}
#[test]
#[ignore = "supervisor executes the H754 candidate; no DAW receipt"]
fn quick_fold_16_capture() {
    let root = env::var("KIRIN_N1836_FOLD_FIXTURE").unwrap();
    let root = Path::new(&root);
    let rate: u32 = env::var("KIRIN_N1836_RATE").unwrap().parse().unwrap();
    let variant = env::var("KIRIN_N1836_VARIANT").unwrap();
    let recipe = env::var("KIRIN_N1836_RECIPE").unwrap();
    let table = fs::read_to_string(env::var("KIRIN_N1836_FOLD_TSV").unwrap()).unwrap();
    let agg = fs::read_to_string(env::var("KIRIN_N1836_FOLD_AGG").unwrap()).unwrap();
    let mut dwells = Vec::new();
    let mut n = 0;
    let mut failed = 0;
    let mut invalid = false;
    for line in table.lines().skip(1) {
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 33);
        if c[0].parse::<u32>().unwrap() != rate || c[1] != variant || c[2] != recipe {
            continue;
        }
        let slot = c[4].parse::<usize>().unwrap();
        let k = c[5].parse::<usize>().unwrap();
        let a = c[7].parse::<usize>().unwrap();
        let b = c[9].parse::<usize>().unwrap();
        let d = c[10].parse::<usize>().unwrap();
        let p = load(&root.join(format!("pre{slot}.f32")));
        assert_eq!(p.len(), a + 8192 + b);
        assert_eq!(sha(&p), c[27]);
        assert_eq!(a, (0.15 * f64::from(rate)).ceil() as usize);
        assert_eq!(b, (0.1 * f64::from(rate)).ceil() as usize);
        let mut lv = [Level::OutOfRange; 3];
        let mut sg = [None; 3];
        let mut lim = [None; 3];
        let mut missing = false;
        for i in 0..3 {
            let q = load(&root.join(format!("post{slot}-{i}.f32")));
            assert_eq!(q.len(), d + p.len());
            assert_eq!(sha(&q[d..]), c[28 + i]);
            assert!(q[..d].iter().all(|v| *v == 0.));
            let y = &q[d + a..d + a + 8192];
            match analyze_folds_above_pre(&p[a..a + 8192], y, f64::from(rate), k, 64) {
                Ok(z) => {
                    lv[i] = z.candidate_total_db;
                    lim[i] = z.limit_db;
                    sg[i] = uncertainty(y, f64::from(rate), k, &z).and_then(|v| v.total);
                }
                Err(_) => {
                    missing = true;
                }
            }
        }
        let (state, val, lo, hi) = if missing {
            invalid = true;
            ("not_measured", None, None, None)
        } else {
            match compare(lv, sg) {
                FoldRepeat::Measured { db } => ("measured", Some(db), None, None),
                FoldRepeat::Varying { low, high } => ("varying", None, Some(low), Some(high)),
                FoldRepeat::Floor => ("below_floor", None, None, None),
                FoldRepeat::OutOfRange => ("out_of_range", None, None, None),
                _ => ("not_measured", None, None, None),
            }
        };
        let eq = |a: Option<f64>, b: &str| {
            a.zip(b.parse::<f64>().ok())
                .is_some_and(|(x, y)| (x - y).abs() <= 0.1)
                || (a.is_none() && b.is_empty())
        };
        let ok = state == c[11]
            && eq(val, c[12])
            && (state != "varying" || (eq(lo, c[13]) && eq(hi, c[14])));
        failed += usize::from(!ok);
        n += 1;
        println!(
            "{rate}\t{variant}\t{recipe}\t{slot}\t{state}\t{val:?}\t{}",
            if ok { "PASS" } else { "FAIL" }
        );
        dwells.push(FoldDwell {
            hz: k as f64 * f64::from(rate) / 8192.,
            values: lv,
            sigma: sg,
            upper: lim,
        });
    }
    assert_eq!(n, 16);
    let result = maximum(&dwells);
    let line = agg
        .lines()
        .skip(1)
        .find(|l| {
            let f: Vec<_> = l.split('\t').collect();
            f[0].parse::<u32>().unwrap() == rate && f[1] == variant && f[2] == recipe
        })
        .unwrap();
    let c: Vec<_> = line.split('\t').collect();
    let state = if invalid {
        "not_measured"
    } else {
        match (result.state, result.reason) {
            (1, _) => "measured",
            (2, _) => "varying",
            (0, 1) => "below_floor",
            _ => "not_measured",
        }
    };
    assert_eq!(c[5], state);
    match state {
        "measured" => assert!((result.values[1] - c[6].parse::<f64>().unwrap()).abs() <= 0.1),
        "varying" => {
            assert!((result.values[0] - c[7].parse::<f64>().unwrap()).abs() <= 0.1);
            assert!((result.values[2] - c[8].parse::<f64>().unwrap()).abs() <= 0.1);
        }
        "below_floor" => assert!((result.values[0] - c[9].parse::<f64>().unwrap()).abs() <= 0.1),
        _ => {}
    }
    assert_eq!(failed, 0);
}

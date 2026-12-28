use kirin_measure::measure_offline::{
    harmonics::Level,
    stereo::{measure_stereo_point, Basis, Capture},
};
use std::{env, fs, path::Path};
fn pcm(p: &Path) -> Vec<f64> {
    let b = fs::read(p).unwrap();
    assert_eq!(b.len() % 4, 0);
    b.as_chunks::<4>()
        .0
        .iter()
        .map(|x| f32::from_le_bytes(*x) as f64)
        .collect()
}
fn db(x: Level) -> Option<f64> {
    match x {
        Level::ObservedDb(v) => Some(v),
        _ => None,
    }
}
fn diff(a: f64, b: f64) -> f64 {
    ((a - b + 180.).rem_euclid(360.) - 180.).abs()
}
#[test]
#[ignore = "supervisor native execution; independent coherent fixture not DAW sweep receipt"]
fn n1836_stereo_matrix_and_summary() {
    let root = env::var("KIRIN_N1836_STEREO_DIR").unwrap();
    let root = Path::new(&root);
    let rate: u32 = env::var("KIRIN_N1836_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1836_RECIPE").unwrap();
    let variant = env::var("KIRIN_N1836_VARIANT").unwrap();
    let basis = env::var("KIRIN_N1836_BASIS").unwrap();
    let hz: f64 = env::var("KIRIN_N1836_HZ").unwrap().parse().unwrap();
    let axes: Vec<char> = basis.chars().collect();
    let kind = if basis == "LR" {
        Basis::LeftRight
    } else {
        Basis::MidSide
    };
    let k = (hz * 8192. / rate as f64).round() as usize;
    let delay = match variant.as_str() {
        "delay512" => 512,
        "delay48000" => 48000,
        _ => 0,
    };
    let text = fs::read_to_string(env::var("KIRIN_N1836_STEREO_TSV").unwrap()).unwrap();
    let summary = fs::read_to_string(env::var("KIRIN_N1836_STEREO_SUMMARY").unwrap()).unwrap();
    let rows: Vec<Vec<&str>> = text
        .lines()
        .skip(1)
        .map(|x| x.split('\t').collect::<Vec<_>>())
        .filter(|c| {
            c[0].parse::<u32>().unwrap() == rate
                && c[1] == variant
                && c[2] == recipe
                && c[6].parse::<f64>().unwrap() == hz
                && basis.contains(c[4])
        })
        .collect();
    assert_eq!(rows.len(), 4);
    for take in 0..3 {
        let p: [Vec<f64>; 2] =
            std::array::from_fn(|i| pcm(&root.join(format!("{}-pre.f32", axes[i]))));
        let q: [Vec<f64>; 2] =
            std::array::from_fn(|i| pcm(&root.join(format!("{}-post{take}.f32", axes[i]))));
        let l: [Vec<f64>; 2] =
            std::array::from_fn(|i| q[i][delay * 2..].iter().step_by(2).copied().collect());
        let r: [Vec<f64>; 2] =
            std::array::from_fn(|i| q[i][delay * 2 + 1..].iter().step_by(2).copied().collect());
        let obj = measure_stereo_point(
            kind,
            [0, 1].map(|i| Capture {
                pre: &p[i],
                post_left: &l[i],
                post_right: &r[i],
            }),
            rate as f64,
            k,
        )
        .unwrap();
        let mut expected = [[None; 2]; 2];
        for c in &rows {
            let i = axes.iter().position(|x| x.to_string() == c[4]).unwrap();
            let j = axes.iter().position(|x| x.to_string() == c[5]).unwrap();
            let v = c[12 + take].parse::<f64>().ok();
            let phase = c[15 + take].parse::<f64>().ok();
            expected[j][i] = v;
            let actual = db(obj.matrix[j][i].gain_db);
            if let Some(v) = v {
                if v > -120. {
                    assert!(actual.is_some_and(|x| (x - v).abs() <= 0.1));
                    assert!(obj.matrix[j][i]
                        .phase_deg
                        .zip(phase)
                        .is_some_and(|(x, y)| diff(x, y) <= 0.1));
                } else {
                    assert!(actual.is_none_or(|x| x <= -120.));
                }
            } else {
                assert!(actual.is_none_or(|x| x <= -120.));
            }
            println!(
                "{}\t{}\t{}\t{}\t{:?}\t{:?}",
                rate, recipe, c[4], c[5], actual, obj.matrix[j][i].phase_deg
            );
        }
        for i in 0..2 {
            let a = expected[i][i];
            let b = expected[1 - i][i];
            if let Some(w) = a.zip(b).map(|(x, y)| y - x) {
                assert!(obj.leakage_db[i]
                    .and_then(db)
                    .is_some_and(|x| (x - w).abs() <= 0.1));
            } else if a.is_none() {
                assert!(obj.leakage_db[i].is_none());
            }
        }
        if let Some(w) = expected[0][0].zip(expected[1][1]).map(|(a, b)| b - a) {
            assert!(obj
                .diagonal_gain_delta_db
                .is_some_and(|x| (x - w).abs() <= 0.1));
            let a = rows
                .iter()
                .find(|c| c[4] == axes[0].to_string() && c[5] == c[4])
                .unwrap()[15 + take]
                .parse::<f64>()
                .ok();
            let b = rows
                .iter()
                .find(|c| c[4] == axes[1].to_string() && c[5] == c[4])
                .unwrap()[15 + take]
                .parse::<f64>()
                .ok();
            if let Some(p) = a.zip(b).map(|(a, b)| b - a) {
                assert!(obj
                    .diagonal_phase_delta_deg
                    .is_some_and(|x| diff(x, p) <= 0.1));
            }
        }
        if variant != "noise_-80" {
            let s: Vec<Vec<&str>> = summary
                .lines()
                .skip(1)
                .map(|x| x.split('\t').collect::<Vec<_>>())
                .filter(|c| {
                    c[0].parse::<u32>().unwrap() == rate
                        && c[1] == variant
                        && c[2] == recipe
                        && c[3].parse::<f64>().unwrap() == hz
                        && c[4] == basis
                })
                .collect();
            assert_eq!(s.len(), 4);
            for c in s {
                let actual = match c[5] {
                    "diagonal_gain_delta_db" => obj.diagonal_gain_delta_db,
                    "diagonal_phase_delta_deg" => obj.diagonal_phase_delta_deg,
                    _ => {
                        let i = if c[5].ends_with(axes[0]) { 0 } else { 1 };
                        obj.leakage_db[i].and_then(db)
                    }
                };
                if c[6] == "value" {
                    let want = c[7].parse::<f64>().unwrap();
                    assert!(actual.is_some_and(|v| if c[5].contains("phase") {
                        diff(v, want) <= 0.1
                    } else {
                        (v - want).abs() <= 0.1
                    }));
                } else if c[6] == "below_floor" {
                    assert!(actual.is_none_or(|v| v <= -120.));
                }
            }
        }
    }
}

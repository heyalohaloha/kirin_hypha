use kirin_measure::measure_offline::{
    harmonics::Level,
    stereo::{measure_stereo_point, Basis, Capture},
};
use rustfft::num_complex::Complex64 as C;
use std::{
    env,
    f64::consts::TAU,
    fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
pub(super) fn transfer(recipe: &str, fs: f64, f: f64) -> [[C; 2]; 2] {
    let zero = C::new(0., 0.);
    let mut a = C::new(1., 0.);
    let mut b = a;
    match recipe {
        "gain_r0" => {}
        "gain_r0.1" => b.re = 10_f64.powf(0.1 / 20.),
        "gain_r1" => b.re = 10_f64.powf(1. / 20.),
        "gain_r6" => b.re = 10_f64.powf(6. / 20.),
        "delay0" => {}
        "delay1" => b = C::from_polar(1., -TAU * f / fs),
        "delay_half" => b = C::from_polar(1., -TAU * f * 0.5 / fs),
        "delay1ms" => b = C::from_polar(1., -TAU * f / 1000.),
        "delay_3s" => b = C::from_polar(1., -TAU * f * 3.),
        "right_invert" => b.re = -1.,
        "right_silent" => b = zero,
        "left_silent" => a = zero,
        "both_silent" => {
            a = zero;
            b = zero;
        }
        "right_lowcut" => {
            let k = (std::f64::consts::PI * 100. / fs).tan();
            let z = C::from_polar(1., -TAU * f / fs);
            b = (C::new(1., 0.) - z) / (1. + k) / (C::new(1., 0.) - z * (1. - k) / (1. + k));
        }
        "width0" | "width50" | "width150" => {
            let w = match recipe {
                "width0" => 0.,
                "width50" => 0.5,
                _ => 1.5,
            };
            let x = C::new((1. + w) / 2., 0.);
            let y = C::new((1. - w) / 2., 0.);
            return [[x, y], [y, x]];
        }
        _ => panic!("unknown stereo recipe {recipe}"),
    }
    [[a, zero], [zero, b]]
}
fn pcm(rate: u32, f: f64, h: [[C; 2]; 2], basis: Basis, axis: usize) -> [Vec<f64>; 3] {
    let v = match basis {
        Basis::LeftRight => {
            if axis == 0 {
                [1., 0.]
            } else {
                [0., 1.]
            }
        }
        Basis::MidSide => [1., if axis == 0 { 1. } else { -1. }],
    };
    let a = h[0][0] * v[0] + h[0][1] * v[1];
    let b = h[1][0] * v[0] + h[1][1] * v[1];
    let mut out: [Vec<f64>; 3] = std::array::from_fn(|_| Vec::with_capacity(2 * rate as usize));
    for i in 0..2 * rate {
        let z = C::from_polar(1., TAU * f * f64::from(i) / f64::from(rate));
        let values = [0.25 * z.im, 0.25 * (a * z).im, 0.25 * (b * z).im];
        // f64 coherent model; fixture cross-check uses float32 storage tolerance.
        for (x, v) in out.iter_mut().zip(values) {
            x.push(v);
        }
    }
    out
}
#[test]
#[ignore = "explicit N1831 stereo oracle and rate/recipe/frequency partition"]
fn stereo_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let f: f64 = env::var("KIRIN_N1835_HZ").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let path = env::var_os("KIRIN_N1835_STEREO_TSV").unwrap();
    let fs = f64::from(rate);
    let h = transfer(&recipe, fs, f);
    let mut points = std::collections::BTreeMap::new();
    let mut diff = 0_f64;
    for (name, basis) in [("LR", Basis::LeftRight), ("MS", Basis::MidSide)] {
        let p = [pcm(rate, f, h, basis, 0), pcm(rate, f, h, basis, 1)];
        for (j, axis) in p.iter().enumerate() {
            let raw = fs::read(dir.join(format!("{name}-{j}.f32"))).unwrap();
            assert_eq!(raw.len(), 4096 * 3 * 4);
            for (i, bytes) in raw.as_chunks::<4>().0.iter().enumerate() {
                diff = diff.max((axis[i % 3][i / 3] - f64::from(f32::from_le_bytes(*bytes))).abs());
            }
        }
        if f <= 0.45 * fs {
            let captures = p.each_ref().map(|a| Capture {
                pre: &a[0],
                post_left: &a[1],
                post_right: &a[2],
            });
            let point =
                measure_stereo_point(basis, captures, fs, (f * 2.).round() as usize).unwrap();
            points.insert(name, point);
        }
    }
    assert!(diff <= 1e-6);
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tcase\thz\tcontext\tmetric\tvalue\tunit\tstate\tqualification\tactual\tbits\tdifference\tstatus").unwrap();
    let mut rows = 0;
    let mut failed = 0;
    let mut unresolved = 0;
    for line in BufReader::new(fs::File::open(path).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 10);
        if c[0].parse::<u32>().unwrap() != rate
            || c[1] != recipe
            || c[2].parse::<f64>().unwrap() != f
        {
            continue;
        }
        rows += 1;
        let ctx = c[3];
        let metric = c[4];
        let derived = ctx == "delay" && metric == "R_relative_to_L_phase_wrapped";
        let known = ctx == "LR" || ctx == "MS" || derived;
        let mut actual = None;
        if derived {
            actual = points.get("LR").and_then(|p| p.diagonal_phase_delta_deg);
        } else if let Some(p) = points.get(ctx) {
            let label = metric.as_bytes();
            assert!(label.len() >= 4);
            let i = usize::from(label[0] != ctx.as_bytes()[0]);
            let j = usize::from(label[3] != ctx.as_bytes()[0]);
            let tr = p.matrix[i][j];
            actual = if metric.ends_with("_gain") {
                match tr.gain_db {
                    Level::ObservedDb(x) => Some(x),
                    _ => None,
                }
            } else {
                tr.phase_deg
            };
        }
        let truth = c[5].parse::<f64>().ok();
        // Circular +/-180 equivalence. Other tolerances are independent table
        // limits pending supervisor native contract, not a completed claim.
        let error = actual.zip(truth).map(|(a, b)| {
            if c[6] == "degree" {
                ((a - b + 180.).rem_euclid(360.) - 180.).abs()
            } else {
                (a - b).abs()
            }
        });
        let state = if derived && f > 0.45 * fs {
            "OUT_OF_RANGE_DIAGNOSTIC"
        } else if !known || c[7] == "out_of_range" {
            "UNRESOLVED"
        } else if (truth.is_none() && actual.is_none()) || error.is_some_and(|e| e <= 0.05) {
            "PASS"
        } else {
            "FAIL"
        };
        failed += usize::from(state == "FAIL");
        unresolved += usize::from(state == "UNRESOLVED");
        writeln!(
            out,
            "{}\t{}\t{}\t{}\t{state}",
            c[..9].join("\t"),
            actual.map(|v| format!("{v:.17e}")).unwrap_or_default(),
            actual
                .map(|v| format!("{:016x}", v.to_bits()))
                .unwrap_or_default(),
            error.map(|v| format!("{v:.17e}")).unwrap_or_default()
        )
        .unwrap();
    }
    assert!(rows > 0);
    out.flush().unwrap();
    println!("STEREO rows={rows} fail={failed} unresolved={unresolved}");
    assert_eq!(failed + unresolved, 0);
}

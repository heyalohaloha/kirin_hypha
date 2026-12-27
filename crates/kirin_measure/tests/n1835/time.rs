use kirin_measure::measure_offline::dynamics::gain_transition;
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
pub(super) fn time_law(recipe: &str) -> (f64, f64, f64, f64) {
    match recipe {
        "tau0.1" => (0.1, 0.1, 0., 0.),
        "tau1" => (1., 1., 0., 0.),
        "tau10" => (10., 10., 0., 0.),
        "tau100" => (100., 100., 0., 0.),
        "tau1000" => (1000., 1000., 0., 0.),
        "hold50" => (10., 100., 50., 0.),
        "lookahead5" => (10., 100., 0., 5.),
        "two_stage" => (10., 100., 0., 0.),
        "delay480" | "unity" => (0., 0., 0., 0.),
        _ => panic!("unknown time recipe {recipe}"),
    }
}
fn time_gain(t: f64, recipe: &str, attack: bool) -> f64 {
    let (a, r, h, l) = time_law(recipe);
    if a == 0. {
        return 1.;
    }
    if attack {
        0.5 + 0.5 * (-(t + l).max(0.) / a).exp()
    } else {
        let x = (t - h).max(0.);
        1. - 0.5
            * if recipe == "two_stage" {
                0.6 * (-x / 5.).exp() + 0.4 * (-x / 100.).exp()
            } else {
                (-x / r).exp()
            }
    }
}
#[test]
#[ignore = "explicit N1829 time envelope oracle and one rate/recipe partition"]
fn time_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let source = PathBuf::from(env::var_os("KIRIN_N1835_TIME_TSV").unwrap());
    let fs = f64::from(rate);
    let count = rate as usize * 5;
    let pre = vec![1.; count];
    let mut diff = 0_f64;
    let mut answers = [None; 4];
    for (j, role) in ["attack", "release"].into_iter().enumerate() {
        let post: Vec<_> = (0..count)
            .map(|i| time_gain(i as f64 / fs * 1000., &recipe, j == 0))
            .collect();
        let raw = fs::read(dir.join(format!("{role}.f32"))).unwrap();
        assert_eq!(raw.len(), 4096 * 4);
        for (p, b) in post.iter().zip(raw.as_chunks::<4>().0.iter()) {
            diff = diff.max((*p - f64::from(f32::from_le_bytes(*b))).abs());
        }
        let (a, b) = if time_law(&recipe).0 == 0. {
            (1., 1.)
        } else if j == 0 {
            (1., 0.5)
        } else {
            (0.5, 1.)
        };
        if let Ok(v) = gain_transition(&pre, &post, 1. / fs, a, b) {
            answers[j * 2] = v.seconds_to_63_percent.map(|s| s * 1000.);
            answers[j * 2 + 1] = v.seconds_10_to_90.map(|s| s * 1000.);
        }
    }
    assert!(diff <= 1e-6);
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tcase\tchannel\tquantity\tunit\tvalue\tlow\thigh\ttolerance\tstate\tcondition\tactual\tbits\tstatus\tinput_diff").unwrap();
    let mut rows = 0;
    let mut failures = 0;
    let mut unresolved = 0;
    for row in BufReader::new(fs::File::open(source).unwrap())
        .lines()
        .skip(1)
    {
        let row = row.unwrap();
        let c: Vec<_> = row.split('\t').collect();
        assert_eq!(c.len(), 12);
        if c[0].parse::<u32>().unwrap() != rate || c[1] != recipe {
            continue;
        }
        rows += 1;
        let known = if c[2] == "L" {
            match c[3] {
                "attack63" => Some(0),
                "attack10_90" => Some(1),
                "release63" => Some(2),
                "release10_90" => Some(3),
                _ => None,
            }
        } else {
            None
        };
        let actual = known.and_then(|k| answers[k]);
        let truth = c[5].parse::<f64>().ok();
        let tol = c[8].parse::<f64>().ok();
        let status = if known.is_none() {
            "UNRESOLVED"
        } else if (truth.is_none() && c[9] == "not_measured" && actual.is_none())
            || actual
                .zip(truth)
                .zip(tol)
                .is_some_and(|((a, b), e)| (a - b).abs() <= e)
        {
            "PASS"
        } else {
            "FAIL"
        };
        failures += usize::from(status == "FAIL");
        unresolved += usize::from(status == "UNRESOLVED");
        let value = actual.map(|v| format!("{v:.17e}")).unwrap_or_default();
        let bits = actual
            .map(|v| format!("{:016x}", v.to_bits()))
            .unwrap_or_default();
        writeln!(
            out,
            "{}\t{value}\t{bits}\t{status}\t{diff:.17e}",
            c[..11].join("\t")
        )
        .unwrap();
    }
    assert!(rows > 0);
    out.flush().unwrap();
    println!("TIME rows={rows} failures={failures} unresolved={unresolved}; aligned envelope adapter only");
    assert_eq!(failures + unresolved, 0);
}

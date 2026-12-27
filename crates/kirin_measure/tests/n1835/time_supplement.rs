//! Conditional finite input evidence through public product math; never a host receipt.
use super::time::time_law;
use kirin_measure::measure_offline::{
    dynamics::gain_transition,
    history::{classify_history, HistoryVerdict, Observation},
    time_response::{impulse_response, step_change_resolved, step_or_burst_response},
};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
};
fn gain_at(t: f64, c: &str, attack: bool, scale: f64) -> f64 {
    let (a, r, h, l) = time_law(c);
    if a == 0. {
        return 1.;
    }
    if attack {
        0.5 + 0.5 * (-(t + l).max(0.) / (a * scale)).exp()
    } else {
        let x = (t - h).max(0.);
        1. - 0.5
            * if c == "two_stage" {
                0.6 * (-x / (5. * scale)).exp() + 0.4 * (-x / (100. * scale)).exp()
            } else {
                (-x / (r * scale)).exp()
            }
    }
}
#[test]
#[ignore = "explicit N1835 conditional time oracle; no host receipt"]
fn time_supplement_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let c = env::var("KIRIN_N1835_RECIPE").unwrap();
    let fs = f64::from(rate);
    let source = env::var_os("KIRIN_N1835_TIME_SUPPLEMENT").unwrap();
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\tcase\tchannel\tmetric\texpected_state\texpected\tactual_state\tactual\tstatus"
    )
    .unwrap();
    let (mut n, mut bad) = (0, 0);
    let mut timing = std::collections::BTreeMap::new();
    for (role, scale) in [("L", 1.), ("R_tau2", 2.), ("L_tau_half_at_loud", 0.5)] {
        for attack in [true, false] {
            let len = rate as usize * 5;
            let post: Vec<_> = (0..len)
                .map(|i| gain_at(i as f64 / fs * 1000., &c, attack, scale))
                .collect();
            let source = vec![1.; len];
            let (a, b) = if attack { (1., 0.5) } else { (0.5, 1.) };
            let m = if time_law(&c).0 == 0. {
                None
            } else {
                gain_transition(&source, &post, 1. / fs, a, b).ok()
            };
            let p = if attack { "attack" } else { "release" };
            timing.insert(
                (role, format!("{p}63")),
                m.as_ref()
                    .and_then(|x| x.seconds_to_63_percent.map(|s| s * 1000.)),
            );
            timing.insert(
                (role, format!("{p}10_90")),
                m.as_ref()
                    .and_then(|x| x.seconds_10_to_90.map(|s| s * 1000.)),
            );
        }
    }
    let mut step = std::collections::BTreeMap::new();
    for (tag, duration) in [("Step", 0.5_f64), ("Burst", 0.008)] {
        let len = (duration * fs).round() as usize;
        let t: Vec<_> = (0..len)
            .map(|i| gain_at(i as f64 / fs * 1000., &c, true, 1.))
            .collect();
        let target = 0.5;
        let tail = (duration.min(0.2) / 4. * fs).round() as usize;
        let settled = time_law(&c).0 > 0.
            && t[len - tail..]
                .iter()
                .all(|x| (x - target).abs() <= 0.005 * target + 1e-6);
        let hold = (0.01_f64.min(duration / 4.) * fs).round() as usize;
        let m = if settled && step_change_resolved(&vec![1.; tail], &t[len - tail..]) {
            step_or_burst_response(&t, fs, 1., target, hold).ok()
        } else {
            None
        };
        step.insert(
            format!("{tag}_overshoot"),
            m.as_ref().map(|v| v.overshoot_percent),
        );
        step.insert(
            format!("{tag}_settle"),
            m.as_ref()
                .and_then(|v| v.settling_seconds.map(|s| s * 1000.)),
        );
    }
    let h = 20. * gain_at(100., &c, false, 1.).log10();
    let obs = |start: u128, v: f64| {
        std::array::from_fn(|i| Observation {
            comparison_key: 1,
            capture_id: start + i as u128,
            gain_db: v,
            phase_deg: None,
        })
    };
    let hist = classify_history(obs(1, 0.), obs(4, h));
    let history = match hist {
        HistoryVerdict::History {
            loud_minus_quiet_db,
            ..
        } => ("history", Some(loud_minus_quiet_db)),
        HistoryVerdict::Stable { .. } => ("stable", None),
        _ => ("unresolved", None),
    };
    let impulse = if ["unity", "delay480"].contains(&c.as_str()) {
        let len = (0.2 * fs).round() as usize;
        let mut x = vec![0.; len];
        x[len / 2] = 1.;
        impulse_response(&x, fs, (0.005 * fs).round() as usize).ok()
    } else {
        None
    };
    for line in BufReader::new(fs::File::open(source).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let a: Vec<_> = line.split('\t').collect();
        assert_eq!(a.len(), 8);
        if a[0].parse::<u32>().unwrap() != rate || a[1] != c {
            continue;
        }
        n += 1;
        let key = a[3];
        let val = timing
            .get(&(a[2], key.to_owned()))
            .copied()
            .or_else(|| step.get(key).copied());
        let (st, v) = if let Some(v) = val {
            (
                if v.is_some() {
                    "measured"
                } else {
                    "not_measured"
                },
                v,
            )
        } else {
            match key {
                "HistoryGain" => history,
                "PreRing" => (
                    if impulse.is_some() {
                        "measured"
                    } else {
                        "not_measured"
                    },
                    impulse.as_ref().map(|v| v.pre_peak_energy_fraction * 100.),
                ),
                "Decay" => {
                    let v = impulse
                        .as_ref()
                        .and_then(|v| v.decay_seconds.map(|s| s * 1000.));
                    (
                        if v.is_some() {
                            "measured"
                        } else {
                            "not_measured"
                        },
                        v,
                    )
                }
                "LowStep_settle" => ("conditional_only", None),
                "raw_delay" => ("diagnostic", None),
                _ => panic!("unknown key {key}"),
            }
        };
        let exp = a[5].parse::<f64>().ok();
        let e = if a[6] == "ms" {
            1000. / fs + 1e-9
        } else {
            1e-6
        };
        let ok = st == a[4]
            && (exp.zip(v).is_some_and(|(x, y)| (x - y).abs() <= e)
                || exp.is_none() && v.is_none());
        let status = if st == "diagnostic" || st == "conditional_only" {
            "UNRESOLVED"
        } else if ok {
            "PASS"
        } else {
            "FAIL"
        };
        bad += usize::from(status == "FAIL");
        writeln!(
            out,
            "{}\t{st}\t{}\t{status}",
            a[..6].join("\t"),
            v.map(|x| x.to_string()).unwrap_or_default()
        )
        .unwrap();
    }
    assert!(n > 0);
    assert_eq!(bad, 0);
}

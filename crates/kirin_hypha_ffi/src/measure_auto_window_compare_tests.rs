//! The whole list behind synthetic chains, written out item by item so that two
//! builds can be compared, with the recording time the simulated DAW spent.
//! `AUTOTIME_OUT=<folder>`; `AUTOTIME_FULL=1` runs the FULL list.
use super::*;
use std::collections::VecDeque;
use std::panic::AssertUnwindSafe;

type Chain = Option<window::Fx>;

fn stereo(mut f: impl FnMut(f64) -> f64 + Clone + 'static) -> window::Fx {
    let mut other = f.clone();
    Box::new(move |[l, r]| [f(f64::from(l)) as f32, other(f64::from(r)) as f32])
}

/// One recirculating delay mixed at -20 dB; `seconds` is its RT60.
fn tail(seconds: f64) -> window::Fx {
    let n = 1_009_usize;
    let gain = 10_f64.powf(-3.0 * n as f64 / (seconds * 48_000.0));
    let mut line: VecDeque<f64> = std::iter::repeat_n(0.0, n).collect();
    stereo(move |x| {
        let y = line.pop_front().unwrap();
        line.push_back(x + y * gain);
        x + y * 0.1
    })
}

fn squeeze() -> window::Fx {
    let mut env = 0.0_f64;
    stereo(move |x| {
        env += if x.abs() > env { 0.01 } else { 0.0004 } * (x.abs() - env);
        x * (env / 0.125).max(1.0).powf(-0.5)
    })
}

fn hiss() -> window::Fx {
    let (mut at, mut seed) = (0_u32, 7_u32);
    stereo(move |x| {
        at += 1;
        seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        let hum = (std::f64::consts::TAU * 60.0 * f64::from(at) / 48_000.0).sin();
        x + 3.0e-4 * hum + f64::from(seed as i32) * 1.0e-13
    })
}

fn chains() -> Vec<(&'static str, usize, Chain)> {
    vec![
        ("bypass", 0, None),
        ("delay-0.3s", 14_400, None),
        ("delay-0.8s", 38_400, None),
        ("delay-1.5s", 72_000, None),
        ("tail-0.6s", 0, Some(tail(0.6))),
        ("tail-1.4s", 0, Some(tail(1.4))),
        ("compressor", 0, Some(squeeze())),
        ("distortion", 0, Some(stereo(|x| (4.0 * x).tanh() / 4.0))),
        ("noise", 0, Some(hiss())),
    ]
}

#[test]
#[ignore = "runs the whole list behind nine chains and writes files: run with --release"]
fn the_list_behind_synthetic_chains_is_written_out() {
    let out = std::path::PathBuf::from(std::env::var("AUTOTIME_OUT").expect("AUTOTIME_OUT"));
    let full = std::env::var_os("AUTOTIME_FULL").is_some();
    let only = std::env::var("AUTOTIME_ONLY").ok();
    let row = WINDOWS[0];
    for (name, delay, fx) in chains() {
        if only
            .as_deref()
            .is_some_and(|o| !o.split(',').any(|n| n == name))
        {
            continue;
        }
        let run = std::panic::catch_unwind(AssertUnwindSafe(|| {
            let mut journal = None;
            let mut side = daw(row);
            side.chain.extend(std::iter::repeat_n(0.0, delay * 2));
            side.full = full;
            side.fx = fx;
            let (mut owner, mut spec, _) =
                ladder_into_body(&mut side, at(row, "aa0000c0", 23_000), 1, None);
            let began = side.ns;
            let (mut log, mut finished, mut take, mut last) = (String::new(), false, 0, began);
            loop {
                let (table, start) = (
                    owner.product.as_ref().unwrap().table.samples().len(),
                    side.ns,
                );
                side.take(&mut owner, &spec, None);
                if std::env::var_os("AUTOTIME_TAKES").is_some() {
                    println!(
                        "TAKE\t{name}\t{take}\t{table}\t{:.3}\t{:.3}",
                        side.captured as f64 / 48_000.0,
                        (side.ns - start) as f64 / 1e9
                    );
                }
                heard(&mut owner, &spec);
                let next = successor(&spec);
                let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
                take += 1;
                if let Some(r) = owner.product.as_ref().unwrap().phase.report.as_ref() {
                    log += &format!(
                        "{}\t{}\t{}\t{take}\t{:.3}\n",
                        r.ordinal,
                        r.kind,
                        r.qualifier,
                        (side.ns - last) as f64 / 1e9
                    );
                    last = side.ns;
                    finished = r.finished == 1;
                    save(&mut owner, &mut journal);
                }
                if finished {
                    break;
                }
                let Some(successor) = following else { break };
                (owner, spec) = (successor, next);
            }
            let seconds = (side.ns - began) as f64 / 1e9;
            (journal, log, finished, take, seconds)
        }));
        let Ok((journal, log, finished, take, seconds)) = run else {
            println!("CHAIN\t{name}\tPANIC");
            continue;
        };
        println!("CHAIN\t{name}\t{finished}\t{take}\t{seconds:.1}");
        std::fs::write(out.join(format!("{name}.items.tsv")), log).unwrap();
        if let Some(saved) = journal.and_then(|j| j.export("compare", 1, &[])) {
            std::fs::write(out.join(format!("{name}.json")), &saved.json).unwrap();
            std::fs::write(out.join(format!("{name}.csv")), &saved.csv).unwrap();
        }
    }
}

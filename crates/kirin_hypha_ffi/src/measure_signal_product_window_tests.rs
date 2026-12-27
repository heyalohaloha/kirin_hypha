//! How long each stopped AUTO take holds the pair, and what it reads, through
//! different chains. Simulated Logic callbacks (1024 frames at 48 kHz); the
//! message-thread period is not modelled. Uses only the shipped C ABI, so the
//! same file also measures the code before a change.
use super::*;
use std::cell::Cell as Flag;
use std::fmt::Write as _;
use std::rc::Rc;

const RATE: f64 = 48_000.0;
pub(super) type Fx = Box<dyn FnMut([f32; 2]) -> [f32; 2]>;

fn each(mut f: impl FnMut(f32) -> f32 + Clone + 'static) -> Fx {
    let mut g = f.clone();
    Box::new(move |[l, r]| [f(l), g(r)])
}

fn one_pole_eq() -> Fx {
    let mut low = 0.0_f32;
    each(move |x| {
        low += 0.12 * (x - low);
        x + 0.15 * low
    })
}

fn compressor() -> Fx {
    let mut env = 0.0_f32;
    each(move |x| {
        let level = x.abs();
        env += if level > env { 0.01 } else { 0.0004 } * (level - env);
        let over = (env / 0.125).max(1.0);
        x * over.powf(-0.5)
    })
}

/// Four recirculating combs and two all-passes, RT60 2 s, mixed at -20 dB.
pub(super) fn reverb() -> Fx {
    let mut combs: Vec<(VecDeque<f32>, f32)> = [1433_usize, 1601, 1867, 2053]
        .iter()
        .map(|&n| {
            let gain = 10_f32.powf(-3.0 * n as f32 / (2.0 * RATE as f32));
            (std::iter::repeat_n(0.0, n).collect(), gain)
        })
        .collect();
    let mut passes: Vec<VecDeque<f32>> = [389_usize, 127]
        .iter()
        .map(|&n| std::iter::repeat_n(0.0, n).collect())
        .collect();
    each(move |x| {
        let mut wet = 0.0;
        for (line, gain) in &mut combs {
            let y = line.pop_front().unwrap();
            line.push_back(x + y * *gain);
            wet += y * 0.25;
        }
        for line in &mut passes {
            let y = line.pop_front().unwrap();
            let v = wet + y * 0.6;
            line.push_back(v);
            wet = y - v * 0.6;
        }
        x + wet * 0.1
    })
}

/// A single late copy. `smear` low-passes it so it no longer matches the mark.
fn echo(seconds: f64, db: f32, smear: f32) -> Fx {
    let n = (seconds * RATE) as usize;
    let mut line: VecDeque<f32> = std::iter::repeat_n(0.0, n).collect();
    let mut state = 0.0_f32;
    let gain = 10_f32.powf(db / 20.0);
    each(move |x| {
        let late = line.pop_front().unwrap();
        line.push_back(x);
        state += smear * (late - state);
        x + state * gain
    })
}

/// A plug-in whose latency follows the flag, in samples.
fn variable_delay(extra: Rc<Flag<usize>>) -> Fx {
    let mut line: VecDeque<[f32; 2]> = std::iter::repeat_n([0.0; 2], 8192).collect();
    Box::new(move |x| {
        line.push_front(x);
        line.truncate(8192);
        line[extra.get()]
    })
}

#[derive(Default)]
struct Run {
    takes: usize,
    finished: bool,
    held: bool,
    frames: Vec<i64>,
    rows: String,
    /// Shortest quiet input before a PRE started writing the next take.
    min_quiet: i64,
    saved: Option<kirin_measure::measure_auto_inventory::session::bundle::Export>,
}

#[derive(Default)]
struct Plan {
    delay: usize,                         // extra fixed latency
    body_fx: Option<Fx>,                  // inserted after the ladder
    all_fx: Option<Fx>,                   // present from the first pilot
    change: Option<(usize, usize, bool)>, // take index, extra samples, persistent
    full: bool,
}

fn drive(plan: Plan, takes: usize) -> Run {
    let mut daw = Daw::new();
    daw.chain.extend(std::iter::repeat_n(0.0, plan.delay * 2));
    daw.full = plan.full;
    let extra = Rc::new(Flag::new(0));
    let mut saved = None;
    daw.fx = plan.all_fx;
    let change = plan.change;
    if change.is_some() {
        daw.fx = Some(variable_delay(Rc::clone(&extra)));
    }
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    if let Some(fx) = plan.body_fx {
        daw.fx = Some(fx);
    }
    let mut run = Run {
        min_quiet: i64::MAX,
        ..Run::default()
    };
    let mut loud_until = i64::MIN / 2;
    for index in 0..takes {
        if let Some((when, samples, persistent)) = change {
            if index == when {
                extra.set(samples);
            } else if index == when + 1 && !persistent {
                extra.set(0);
            }
        }
        let raw = &mut *owner as *mut KirinSignalTrialOwner;
        let (begin, mut wrote) = (daw.render, false);
        daw.captured = 0;
        let mut returned = false;
        for _ in 0..1_500 {
            let start = daw.render;
            // What POST is about to receive, one chain delay ahead of PRE.
            daw.block(raw, &at);
            if daw.last.0 != 0 && !wrote {
                wrote = true;
                run.min_quiet = run.min_quiet.min(start - loud_until);
            }
            if let Some(i) = daw.tail_loud {
                loud_until = start + i;
            }
            if unsafe { kirin_hypha_signal_trial_reclaimed(raw) } == 1 {
                returned = true;
                break;
            }
        }
        if !returned {
            run.held = true;
            break;
        }
        run.takes += 1;
        run.frames.push(daw.render - begin);
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(packet) = owner.product.as_mut().unwrap().phase.file_part.take() {
            let (part, receipt) = *packet;
            let file = saved.get_or_insert_with(|| part.begin().unwrap());
            assert!(file.append(part, receipt).is_some());
        }
        let product = owner.product.as_ref().unwrap();
        let _ = writeln!(run.rows, "take {index} delay {:?}", product.observed_delay);
        if let Some(p) = product.phase.report.as_ref() {
            let _ = writeln!(
                run.rows,
                "point {} kind {} count {} value {:.9} low {:.9} high {:.9} hz {:.6} peak {:.6} input {:.9} q {} gaps {} levels {:?} curve {:?}",
                p.ordinal, p.kind, p.count, p.value, p.low, p.high, p.hz, p.peak,
                p.measured_input, p.qualifier, p.gaps, p.levels, p.curve
            );
            if p.finished == 1 {
                run.finished = true;
                break;
            }
        }
        let Some(following) = following else {
            break;
        };
        owner = following;
        at = next;
    }
    run.saved = saved.and_then(|f| f.export("synthetic", 1_790_000_000_000, &[]));
    run
}

fn report(name: &str, run: &Run) {
    let total: i64 = run.frames.iter().sum();
    let mean = total as f64 / RATE / run.frames.len().max(1) as f64;
    println!(
        "WINDOW {name}: takes {} finished {} held {} mean {mean:.3} s total {:.1} min min_quiet {:.3} s",
        run.takes,
        run.finished,
        run.held,
        total as f64 / RATE / 60.0,
        run.min_quiet as f64 / RATE,
    );
    if let Some(dir) = std::env::var_os("AUTOFAST_OUT") {
        let path = std::path::Path::new(&dir).join(format!("{name}.txt"));
        let frames: Vec<String> = run.frames.iter().map(|n| n.to_string()).collect();
        std::fs::write(path, format!("{}frames {}\n", run.rows, frames.join(","))).unwrap();
        if let Some(saved) = &run.saved {
            let base = std::path::Path::new(&dir).join(format!("{name}.hyphameasure"));
            std::fs::write(&base, &saved.json).unwrap();
            std::fs::write(base.with_extension("csv"), &saved.csv).unwrap();
        }
    }
}

fn whole(name: &str, plan: Plan) -> Run {
    let run = drive(plan, 2_000);
    report(name, &run);
    run
}

#[test]
#[ignore = "both AUTO lists through five chains: run with --release"]
fn whole_auto_time_through_chains() {
    for (list, full) in [("quick", false), ("full", true)] {
        let base = || Plan {
            full,
            ..Plan::default()
        };
        for (name, plan) in [
            ("pass", base()),
            (
                "eq",
                Plan {
                    all_fx: Some(one_pole_eq()),
                    ..base()
                },
            ),
            (
                "compressor",
                Plan {
                    all_fx: Some(compressor()),
                    ..base()
                },
            ),
            (
                "delay4096",
                Plan {
                    delay: 4096,
                    ..base()
                },
            ),
            (
                "reverb2s",
                Plan {
                    body_fx: Some(reverb()),
                    ..base()
                },
            ),
        ] {
            whole(&format!("{list}-{name}"), plan);
        }
    }
}

#[test]
#[ignore = "late echoes and a latency change: run with --release"]
fn late_echo_and_latency_change() {
    for (seconds, db) in [(1.2, -40.0), (1.2, -70.0), (1.8, -40.0), (1.8, -70.0)] {
        for (kind, smear) in [("exact", 1.0), ("smeared", 0.02)] {
            let name = format!("echo-{seconds}-{}-{kind}", -db);
            let plan = Plan {
                body_fx: Some(echo(seconds, db, smear)),
                ..Plan::default()
            };
            report(&name, &drive(plan, 12));
        }
    }
    for (name, when, persistent) in [
        ("latency-take2-once", 4, false),
        ("latency-take2-stays", 4, true),
        ("latency-item-start", 3, true),
    ] {
        for samples in [1, 2_400] {
            let plan = Plan {
                change: Some((when, samples, persistent)),
                ..Plan::default()
            };
            report(&format!("{name}-{samples}"), &drive(plan, 9));
        }
    }
}

#[test]
fn a_repeat_never_starts_over_remaining_sound() {
    let pass = drive(Plan::default(), 9);
    assert_eq!(pass.takes, 9);
    assert!(pass.min_quiet >= RATE as i64, "{}", pass.min_quiet);
    let wet = drive(
        Plan {
            body_fx: Some(reverb()),
            ..Plan::default()
        },
        6,
    );
    assert!(wet.takes == 0 || wet.min_quiet >= (RATE / 50.0) as i64);
}

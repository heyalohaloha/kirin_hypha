//! Twelve processings at every rate, clean, quieter and with noise, against the
//! harmonics of the processing itself: what a steady sine would show if nothing
//! above half the rate folded back. A sweep reads each harmonic on its own
//! path, so folded orders that land on the same frequency at one exact pitch
//! are not part of the value. Half-wave has the closed form 4 / (pi (n^2 - 1))
//! for even n and no odd ones; the others have no memory, so one long period
//! gives their harmonics at every pitch. A value shown is within 0.5 dB.
use super::*;

const RECIPES: [&str; 12] = [
    "identity", "gain6", "polarity", "tanh", "asym", "clip", "half", "quant16", "quant12",
    "quant3", "H2", "H3",
];
/// Level in dBFS and noise in dBFS.
const VARIANTS: [(f64, Option<f64>); 3] = [(-18., None), (-40., None), (-18., Some(-80.))];

fn recipe(name: &str, x: f64) -> f64 {
    let step = |bits: i32| (x * 2_f64.powi(bits - 1)).round_ties_even() / 2_f64.powi(bits - 1);
    match name {
        "gain6" => x * 10_f64.powf(-6. / 20.),
        "polarity" => -x,
        "tanh" => (3. * x).tanh() / 3.,
        "asym" => ((4. * (x + 0.12)).tanh() - 0.48_f64.tanh()) / 4.,
        "clip" => x.clamp(-0.15, 0.15),
        "half" => x.max(0.),
        "quant16" => step(16),
        "quant12" => step(12),
        "quant3" => step(3),
        "H2" => x + 0.2 * x * x,
        "H3" => x + 0.6 * x * x * x,
        _ => x,
    }
}

/// Orders 2 to 5 over the first, in dB; None where there is none.
fn expected(name: &str, a: f64) -> [Option<f64>; 4] {
    const M: usize = 1 << 18;
    if name == "half" {
        return std::array::from_fn(|j| {
            let n = (j + 2) as f64;
            (j % 2 == 0).then(|| 20. * (4. / (PI * (n * n - 1.))).log10())
        });
    }
    let mut y: Vec<_> = (0..M)
        .map(|i| {
            let x = a * (2. * PI * i as f64 / M as f64).sin();
            Complex::new(recipe(name, x), 0.)
        })
        .collect();
    FftPlanner::<f64>::new().plan_fft_forward(M).process(&mut y);
    let first = y[1].norm();
    std::array::from_fn(|j| {
        let size = y[j + 2].norm();
        (size > 1e-10 * first).then(|| 20. * (size / first).log10())
    })
}

/// Shown values that are wrong, and how many were shown.
fn case(rate: u32, name: &str, (level, noise): (f64, Option<f64>)) -> (usize, Vec<String>) {
    let a = 10_f64.powf(level / 20.);
    let sweep = sweep_at(rate);
    let peak = sweep.iter().fold(0.0_f64, |p, x| p.max(f64::from(x.abs())));
    let pre: Vec<f32> = sweep
        .iter()
        .map(|&x| (f64::from(x) / peak * a) as f32)
        .collect();
    let y: Vec<f64> = pre.iter().map(|&v| recipe(name, f64::from(v))).collect();
    let rms = noise.map_or(0., |db| 10_f64.powf(db / 20.));
    let heard = match noise {
        None => QuietFloor::VerifiedZero,
        Some(_) => QuietFloor::Measured(
            rms / f64::from(crate::measure_probe_signal::RESPONSE_FRAMES).sqrt(),
        ),
    };
    let floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero, heard]; 3]).unwrap();
    let mut wrong = Vec::new();
    let Some(tolerance) = inverse_floor(&pre, rate, floor) else {
        return (0, wrong);
    };
    let mut random = Random(0x9e37_79b9_7f4a_7c15 ^ (u64::from(rate) * 31 + name.len() as u64));
    let ticket = ticket_at(rate);
    let parts = [1, 2, 3].map(|id| {
        let mut with = |v: f64| (v + if rms > 0. { rms * random.gauss() } else { 0. }) as f32;
        let post: Vec<f32> = y.iter().map(|&v| with(v)).collect();
        let quiet: Vec<f32> = (0..rate as usize / 2).map(|_| with(0.)).collect();
        let id = NonZeroU64::new(id).unwrap();
        let take = Take::from_aligned_capture(ticket, id, &pre, &post, rate, 0.0, floor).unwrap();
        let outside = Outside {
            after: &[],
            quiet: &quiet,
        };
        Separated::from_measured(&take, rate, tolerance)
            .and_then(|p| p.with_reference(&pre, floor, outside))
    });
    let [Some(p), Some(q), Some(r)] = parts else {
        return (0, wrong);
    };
    let truth = expected(name, a);
    let mut shown = 0;
    let rows = repeated_orders_with_floor(&[p, q, r]).unwrap().rows;
    for (row, hz) in rows.iter().zip(FREQ) {
        for (j, value) in row.iter().enumerate() {
            let Repeatability::Measured { db, .. } = *value else {
                continue;
            };
            shown += 1;
            if !truth[j].is_some_and(|t| (db - t).abs() <= 0.5) {
                wrong.push(format!(
                    "{rate} {name} {level} {noise:?} {hz} Hz H{}: {db} for {:?}",
                    j + 2,
                    truth[j]
                ));
            }
        }
    }
    (shown, wrong)
}

/// 48 kHz, three processings by default; KIRIN_FULL_TRUTH=1 runs all of them.
#[test]
fn shown_harmonics_match_the_processing_itself() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let rates: &[u32] = if full { &super::RATES } else { &[48_000] };
    let variants = &VARIANTS[..if full { 3 } else { 1 }];
    let recipes: Vec<&str> = RECIPES
        .into_iter()
        .filter(|r| full || ["tanh", "asym", "half"].contains(r))
        .collect();
    let mut cases = Vec::new();
    for &rate in rates {
        for &name in &recipes {
            cases.extend(variants.iter().map(|&v| (rate, name, v)));
        }
    }
    let results: Vec<_> = std::thread::scope(|scope| {
        let threads: Vec<_> = (0..4)
            .map(|worker| {
                let cases = &cases;
                scope.spawn(move || {
                    cases
                        .iter()
                        .skip(worker)
                        .step_by(4)
                        .map(|&(rate, name, v)| (name, case(rate, name, v)))
                        .collect::<Vec<_>>()
                })
            })
            .collect();
        threads
            .into_iter()
            .flat_map(|t| t.join().unwrap())
            .collect()
    });
    for &name in &recipes {
        let shown: usize = results.iter().filter(|r| r.0 == name).map(|r| r.1 .0).sum();
        println!("PERIODIC\t{name}\tshown {shown}");
    }
    let wrong: Vec<_> = results.iter().flat_map(|r| r.1 .1.iter()).collect();
    assert!(
        wrong.is_empty(),
        "{} wrong: {:#?}",
        wrong.len(),
        &wrong[..wrong.len().min(40)]
    );
    assert!(results.iter().any(|r| r.1 .0 > 0));
}

/// A sound that stays at one frequency is taken out of what is left over, and
/// the values that then appear are checked here: none may move by 0.1 dB, and
/// none may appear for an order that is not there. The quiet output is silent,
/// so the reading has to find the sound by itself.
#[test]
fn a_sound_at_one_frequency_moves_no_value() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let lines: &[f64] = if full {
        &[50., 60., 180., 997., 3_000., 8_000.]
    } else {
        &[50., 3_000.]
    };
    let rates: &[u32] = if full { &[48_000, 96_000] } else { &[48_000] };
    let a = 10_f64.powf(-18. / 20.);
    let (mut shown, mut wrong) = (0, Vec::new());
    for &rate in rates {
        let sweep = sweep_at(rate);
        let peak = sweep.iter().fold(0.0_f64, |p, x| p.max(f64::from(x.abs())));
        let pre: Vec<f32> = sweep
            .iter()
            .map(|&x| (f64::from(x) / peak * a) as f32)
            .collect();
        let silent = vec![0.; rate as usize / 2];
        let floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap();
        let tolerance = inverse_floor(&pre, rate, floor).unwrap();
        let ticket = ticket_at(rate);
        for name in ["H3", "asym", "half"] {
            let truth = expected(name, a);
            for &line in lines {
                for level in [-60., -90.] {
                    let size = 10_f64.powf(level / 20.);
                    let post: Vec<f32> = pre
                        .iter()
                        .enumerate()
                        .map(|(i, &x)| {
                            let at = 2. * PI * line * i as f64 / f64::from(rate);
                            (recipe(name, f64::from(x)) + size * at.sin()) as f32
                        })
                        .collect();
                    let part = |id| {
                        let id = NonZeroU64::new(id).unwrap();
                        let take =
                            Take::from_aligned_capture(ticket, id, &pre, &post, rate, 0.0, floor)
                                .unwrap();
                        let outside = Outside {
                            after: &[],
                            quiet: &silent,
                        };
                        Separated::from_measured(&take, rate, tolerance)
                            .and_then(|p| p.with_reference(&pre, floor, outside))
                    };
                    let [Some(p), Some(q), Some(r)] = [1, 2, 3].map(part) else {
                        continue;
                    };
                    let rows = repeated_orders_with_floor(&[p, q, r]).unwrap().rows;
                    for (row, hz) in rows.iter().zip(FREQ) {
                        for (j, value) in row.iter().enumerate() {
                            let Repeatability::Measured { db, .. } = *value else {
                                continue;
                            };
                            shown += 1;
                            if !truth[j].is_some_and(|t| (db - t).abs() <= 0.1) {
                                wrong.push(format!(
                                    "{rate} {name} line {line} Hz {level} dB, {hz} Hz H{}: {db} for {:?}",
                                    j + 2,
                                    truth[j]
                                ));
                            }
                        }
                    }
                }
            }
        }
    }
    println!("LINES\tshown {shown}\twrong {}", wrong.len());
    assert!(
        wrong.is_empty(),
        "{} wrong: {:#?}",
        wrong.len(),
        &wrong[..wrong.len().min(40)]
    );
    assert!(shown > 0);
}

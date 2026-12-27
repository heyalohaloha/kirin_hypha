//! Prints what the product engine reads for the GAIN and STATIC points of QUICK
//! through eight processings. The truth is computed elsewhere (Python).
//! Run by hand: `cargo test --test measure_truth_levels -- --ignored --nocapture`.
use kirin_measure::measure_auto_inventory::session::Cell;
use kirin_measure::measure_dynamics_timing::{read_static_step, StaticStepReadback};
use kirin_measure::measure_offline::harmonics::analyze_coherent_tone;
use kirin_measure::measure_probe_signal::program::resolve_cell_for_layout;
use std::f64::consts::TAU;
use std::num::NonZeroU64;

const EFFECTS: [&str; 8] = [
    "identity",
    "gain_plus3",
    "left_eq_3200_q2_plus4",
    "tanh2_half",
    "h2_minus60_at_1k_minus18",
    "delay_2ms",
    "compressor_4to1_10_100",
    "hum100_minus80",
];

/// The same textbook definitions as the truth side, applied to the left lane.
/// `peak` is the commanded peak level in dBFS.
fn apply(x: &[f64], rate: f64, effect: &str, peak: f64) -> Vec<f64> {
    match effect {
        "identity" => x.to_vec(),
        "gain_plus3" => x.iter().map(|v| v * 10_f64.powf(3. / 20.)).collect(),
        "left_eq_3200_q2_plus4" => {
            let a = 10_f64.powf(4. / 40.);
            let w = TAU * 3200. / rate;
            let al = w.sin() / 4.;
            let a0 = 1. + al / a;
            let b = [(1. + al * a) / a0, -2. * w.cos() / a0, (1. - al * a) / a0];
            let c = [-2. * w.cos() / a0, (1. - al / a) / a0];
            let (mut s0, mut s1) = (0., 0.);
            x.iter()
                .map(|&v| {
                    let y = b[0] * v + s0;
                    s0 = b[1] * v - c[0] * y + s1;
                    s1 = b[2] * v - c[1] * y;
                    y
                })
                .collect()
        }
        "tanh2_half" => x.iter().map(|v| (2. * v).tanh() / 2.).collect(),
        "h2_minus60_at_1k_minus18" => {
            let q = 2. * 0.001 / 10_f64.powf(-18. / 20.);
            let mean = 10_f64.powf(peak / 10.) / 2.;
            x.iter().map(|v| v + q * (v * v - mean)).collect()
        }
        "delay_2ms" => {
            let d = (0.002 * rate).round() as usize;
            (0..x.len())
                .map(|i| if i < d { 0. } else { x[i - d] })
                .collect()
        }
        // The ideal steady state of the law: a constant gain for a steady tone.
        "compressor_4to1_10_100" => {
            let g = 10_f64.powf(-(peak + 18.).max(0.) * 0.75 / 20.);
            x.iter().map(|v| v * g).collect()
        }
        "hum100_minus80" => x
            .iter()
            .enumerate()
            .map(|(i, v)| v + 1e-4 * (TAU * 100. * i as f64 / rate).sin())
            .collect(),
        _ => unreachable!(),
    }
}

#[test]
#[ignore = "prints a table for the truth sheet"]
fn quick_levels() {
    let mut cells = vec![];
    for step in [14_u8, 34, 52] {
        for level in [-2400_i16, -1200, 0] {
            cells.push(("Gain", Cell::Gain(step, level), level));
        }
    }
    for level in [-4200_i16, -3600, -3000, -2400, -1800, -1200, -600, 0] {
        cells.push(("Static", Cell::Static(level), level));
    }
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for &(name, cell, level) in &cells {
            let id = NonZeroU64::new(1).unwrap();
            let got = resolve_cell_for_layout(cell, rate, id, 1, 0.0, false)
                .unwrap()
                .with_sync(rate, 0.0)
                .unwrap();
            let hz = got.recipe.actual_hz;
            let table = got.program.into_table();
            let sync = table.sync_frames();
            let all: Vec<f64> = table.samples().iter().map(|&v| f64::from(v)).collect();
            let peak = f64::from(level) / 100.;
            for effect in EFFECTS {
                let out = apply(&all, f64::from(rate), effect, peak);
                // The product aligns by the measured delay before reading.
                let lag = if effect == "delay_2ms" {
                    (0.002 * f64::from(rate)).round() as usize
                } else {
                    0
                };
                let mut tail = out[sync + lag..].to_vec();
                if lag > 0 {
                    let at = out.len() - lag;
                    tail.extend_from_slice(&apply(&all, f64::from(rate), "identity", peak)[at..]);
                }
                let pre = &all[sync..];
                // POST travels as 32-bit samples.
                let post: Vec<f64> = tail.iter().map(|&v| f64::from(v as f32)).collect();
                let (from, bin, state) = if name == "Gain" {
                    (0, hz as usize, "value")
                } else {
                    let a: Vec<f32> = pre.iter().map(|&v| v as f32).collect();
                    let b: Vec<f32> = post.iter().map(|&v| v as f32).collect();
                    let r = rate as usize;
                    let state = match read_static_step(&a, &b, rate / 100, rate, -100.) {
                        Some(StaticStepReadback::Settled(_)) => "value",
                        Some(StaticStepReadback::Unsettled { .. }) => "unsettled",
                        None => "unread",
                    };
                    (a.len() - r / 10, 100, state)
                };
                let read = (state == "value" && post.len() == pre.len())
                    .then(|| {
                        analyze_coherent_tone(
                            &pre[from..],
                            &post[from..],
                            None,
                            f64::from(rate),
                            bin,
                        )
                        .ok()
                    })
                    .flatten();
                let value = read.map(|q| q.post_fundamental_dbfs - q.pre_fundamental_dbfs);
                println!(
                    "ROW\t{name}\t{rate}\t{}\t{hz}\t{effect}\t{}\t{}",
                    peak,
                    value.map_or(String::new(), |v| format!("{v:.6}")),
                    if value.is_some() {
                        "value"
                    } else if state == "value" {
                        "rejected"
                    } else {
                        state
                    },
                );
            }
        }
    }
}

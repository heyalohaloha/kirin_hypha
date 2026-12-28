//! Prints every report of the whole QUICK list behind processings whose answers
//! are known. The answers are computed outside the product (Python); nothing is
//! judged here. Run by hand:
//! `cargo test --release --lib auto_truth -- --ignored --nocapture`.
use super::*;

fn dump(name: &str, fx: Chain) -> Vec<(u32, u32, u32)> {
    let mut seen = Vec::new();
    let mut daw = Daw::new();
    daw.fx = Some(fx);
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    for _ in 0..200 {
        if !returned(&mut daw, &mut owner, &at) {
            println!("END\t{name}\tnot returned");
            return seen;
        }
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(r) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            seen.push((r.ordinal, r.kind, r.qualifier));
            println!(
                "REP\t{name}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{:?}",
                r.ordinal,
                r.kind,
                r.qualifier,
                r.missing,
                r.value,
                r.low,
                r.high,
                r.hz,
                r.peak,
                r.measured_input,
                r.levels
            );
            // The direct columns: flag 64 marks a point that was not measured. The
            // count said is the measured ones, and the others carry no value.
            if matches!(r.kind, 32 | 35) {
                let absent = |row: &[f64]| row[0] as u32 & 64 != 0;
                // Flag 2 is a direct value. A bin can also have neither it nor
                // flag 64 (20 kHz at 44.1 kHz): no value, and it is not counted.
                let measured = r.curve.iter().filter(|row| row[0] as u32 & 2 != 0);
                assert_eq!(
                    measured.count(),
                    r.qualifier as usize,
                    "{name} {}",
                    r.ordinal
                );
                for row in r.curve.iter().filter(|row| row[0] as u32 & 18 == 0) {
                    assert!(row[2..4].iter().all(|v| *v == 0.), "{name} {row:?}");
                }
                for row in r.curve.iter().filter(|row| absent(&row[..])) {
                    assert!(row[2..10].iter().all(|v| *v == 0.), "{name} {row:?}");
                }
            }
            for (i, row) in r.curve.iter().enumerate().filter(|(_, row)| row[0] != 0.) {
                println!("ROW\t{name}\t{}\t{}\t{i}\t{row:?}", r.ordinal, r.kind);
            }
            if r.finished == 1 {
                println!("END\t{name}\tfinished");
                return seen;
            }
        }
        let Some(successor) = following else {
            println!("END\t{name}\tno successor");
            return seen;
        };
        (owner, at) = (successor, next);
    }
    seen
}

#[test]
#[ignore = "prints the reports for the truth sheet: run with --release"]
fn auto_truth_quick() {
    let half = |m: f32| {
        move |[l, r]: [f32; 2]| {
            let (mid, side) = (0.5 * (l + r), 0.5 * (l - r) * m);
            [mid + side, mid - side]
        }
    };
    let mut line = VecDeque::from(vec![[0.0_f32; 2]; 137]);
    let delay: Chain = Box::new(move |frame| {
        line.push_back(frame);
        line.pop_front().unwrap()
    });
    let all: Vec<(&str, Chain)> = vec![
        ("identity", Box::new(|f| f)),
        ("gain_half", each(|x| 0.5 * x)),
        ("invert", each(|x| -x)),
        ("delay137", delay),
        ("bell1k6", chain(true, false)),
        ("tanh2_half", each(|x| (2.0 * x).tanh() / 2.0)),
        ("side_half", Box::new(half(0.5))),
        ("lowpass6k", each(one_pole(6_000.0))),
    ];
    for (name, fx) in all {
        let _ = dump(name, fx);
    }
}

/// The same processings at the other rates. Coefficients stay per sample, so
/// the answers follow from the rate alone (`product_quick_truth.py <log> <rate>`).
#[test]
#[ignore = "prints the reports for the truth sheet at other rates"]
fn auto_truth_rates() {
    let rate = std::env::var("KIRIN_TRUTH_RATE").expect("KIRIN_TRUTH_RATE");
    DAW_RATE.set(rate.parse().expect("a sample rate"));
    auto_truth_quick();
}

/// Chains behind which some items have no number to give. Prints what each of
/// the 34 items says then (`auto_absent` in the sheet).
#[test]
#[ignore = "prints the reports for the absence sheet: run with --release"]
fn auto_truth_absent() {
    let mut wrong = Vec::new();
    let both = |mut f: Box<dyn FnMut(f32, usize) -> f32>| -> Chain {
        let mut at = 0usize;
        Box::new(move |[l, r]: [f32; 2]| {
            let n = at;
            at += 1;
            [f(l, n), f(r, n)]
        })
    };
    let mut state = 0x2545_f491_u32;
    let mut noise = move || {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        (state as f32 / u32::MAX as f32 - 0.5) * 2.
    };
    let mut seed = 0x9e37_79b9_u32;
    let mut loud = move || {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        (seed as f32 / u32::MAX as f32 - 0.5) * 2.
    };
    let secs = |n: usize| n as f32 / 48_000.;
    let turn = std::f32::consts::TAU;
    let mut line = VecDeque::from(vec![0.0_f32; 4800]);
    let all: Vec<(&str, Chain)> = vec![
        ("tiny_gain", both(Box::new(|x, _| 1e-4 * x))),
        ("noise", both(Box::new(move |x, _| x + 1e-4 * noise()))),
        ("loud_noise", both(Box::new(move |x, _| x + 1e-3 * loud()))),
        (
            "tremolo",
            both(Box::new(move |x, n| {
                x * (1. + 0.3 * (turn * 1.3 * secs(n)).sin())
            })),
        ),
        (
            "gate",
            both(Box::new(|x, _| if x.abs() < 0.05 { 0. } else { x })),
        ),
        ("clip", both(Box::new(|x, _| x.clamp(-0.05, 0.05)))),
        (
            "hum",
            both(Box::new(move |x, n| {
                x + 0.03 * (turn * 50. * secs(n / 2)).sin()
            })),
        ),
        (
            "echo",
            Box::new(move |[l, r]: [f32; 2]| {
                let wet = line.pop_front().unwrap();
                line.push_back(l + 0.8 * wet);
                [l + 0.5 * wet, r + 0.5 * wet]
            }),
        ),
    ];
    for (name, fx) in all {
        // One chain whose ladder is refused must not hide the others.
        let run = std::panic::AssertUnwindSafe(move || dump(name, fx));
        let Ok(seen) = std::panic::catch_unwind(run) else {
            // Only these two are refused at the ladder; the others are judged.
            assert!(
                !matches!(name, "noise" | "loud_noise"),
                "{name} did not finish"
            );
            println!("END\t{name}\tladder not passed");
            continue;
        };
        for &(ordinal, kind, qualifier) in expected(name) {
            let got = seen.iter().find(|r| r.0 == ordinal).map(|r| (r.1, r.2));
            if got != Some((kind, qualifier)) {
                wrong.push((name, ordinal, got, (kind, qualifier)));
            }
        }
    }
    assert!(wrong.is_empty(), "chain, item, got, expected: {wrong:?}");
}

/// Items with no number behind each chain, as (ordinal, kind, qualifier).
/// The screen and the saved words follow from these two numbers.
fn expected(chain: &str) -> &'static [(u32, u32, u32)] {
    match chain {
        // 足す雑音は ±1e-4 の一様（約 -84.8 dBFS）で、-18 dBFS の正弦より約 64 dB 小さい。測れる。
        "noise" => &[
            (3, 23, 1),   // 掃引の点が出る（測れた点の数の報告、qualifier 1）
            (14, 18, 0),  // 従来どおり
            (21, 18, 0),  // 従来どおり
            (25, 25, 6),  // 足した雑音は倍音を作らないので、倍音は床より下（6）
            (28, 32, 31), // 直接の列は 31 点すべて
            (31, 35, 31), // 直接の列は 31 点すべて
        ],
        // ±1e-3 の一様な雑音（約 -65 dBFS）。倍音側の直接の列は 31 点のうち 20 点と 22 点だけが
        // 測れる。測れない点には値を出さない（dump の中で列の中身も照らす）。
        "loud_noise" => &[
            (3, 23, 1),
            (14, 18, 0),
            (21, 18, 0),
            (25, 25, 6),
            (28, 32, 20),
            (31, 35, 22),
        ],
        // The level moves: no settled curve, no transition, no plateau.
        "tremolo" => &[(14, 18, 3), (21, 18, 3), (22, 22, 0), (23, 20, 0)],
        // -80 dB: the quiet tail cannot be told from the signal; no loudness.
        "tiny_gain" => &[(14, 18, 0), (18, 18, 0), (32, 48, 5)],
        _ => &[],
    }
}

// Stand-in DAW uses its existing 64-frame return; the injected one-sample
// delay must remain 1 above this known physical reference, never be hidden.
#[test]
#[ignore = "N1880 full native product fixtures; run four rates in supervisor helper"]
fn n1880_null_chain_quick_full_stereo() {
    let rate = std::env::var("KIRIN_TRUTH_RATE")
        .unwrap_or_else(|_| "48000".into())
        .parse::<u32>()
        .unwrap();
    DAW_RATE.set(rate);
    for full in [false, true] {
        for name in ["identity", "gain_half", "invert", "delay1"] {
            let mut line = VecDeque::from(vec![[0.0_f32; 2]; 1]);
            let fx: Chain = match name {
                "identity" => Box::new(|f| f),
                "gain_half" => each(|x| 0.5 * x),
                "invert" => each(|x| -x),
                _ => Box::new(move |f| {
                    line.push_back(f);
                    line.pop_front().unwrap()
                }),
            };
            let mut daw = Daw::new();
            daw.full = full;
            daw.fx = Some(fx);
            let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
            let mut complete = false;
            let mut seen = std::collections::BTreeSet::new();
            for _ in 0..2000 {
                assert!(
                    returned(&mut daw, &mut owner, &at),
                    "{rate} {full} {name}: no return"
                );
                let next = successor(&at);
                let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
                if let Some(r) = owner.product.as_ref().unwrap().phase.report.as_ref() {
                    assert!(seen.insert(r.ordinal), "duplicated observed ordinal");
                    println!("N1880_REP\t{rate}\t{full}\t{name}\t{}\t{}\t{}\t{:016x}\t{:016x}\t{:016x}\t{:016x}\t{:?}",
                        r.ordinal,r.kind,r.qualifier,r.value.to_bits(),r.low.to_bits(),r.high.to_bits(),r.hz.to_bits(),r.levels);
                    for (i, row) in r.curve.iter().enumerate().filter(|(_, row)| row[0] != 0.) {
                        println!(
                            "N1880_ROW\t{rate}\t{full}\t{name}\t{}\t{}\t{i}\t{row:?}",
                            r.ordinal, r.kind
                        );
                    }
                    if r.kind == 10 {
                        let hope = (CHAIN_DELAY + usize::from(name == "delay1")) as f64;
                        assert!(
                            (r.value - hope).abs() <= 0.05,
                            "{rate} {full} {name}: lag {}",
                            r.value
                        );
                    }
                    if r.finished == 1 {
                        complete = true;
                        break;
                    }
                }
                (owner, at) = (following.expect("no successor before complete"), next);
            }
            assert!(complete, "{rate} {full} {name}: never reached complete");
            println!("N1880_END\t{rate}\t{full}\t{name}\t{}", seen.len());
        }
    }
}

/// Numbers audit 1, counter-example 2 on the QUICK list:
/// y[n] = 0.8 x[n] + 0.2 x[n-1]. `product_quick_truth.py` reads the rows.
#[test]
#[ignore = "prints the reports for the truth sheet: run with --release"]
fn numbers1_counter_02_dry_wet_quick() {
    let mut before = [0_f32; 2];
    let _ = dump(
        "dry_wet",
        Box::new(move |x: [f32; 2]| {
            let out = [0, 1].map(|c| 0.8 * x[c] + 0.2 * before[c]);
            before = x;
            out
        }),
    );
}

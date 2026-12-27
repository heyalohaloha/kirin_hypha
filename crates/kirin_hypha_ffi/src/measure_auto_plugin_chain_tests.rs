//! The chain an engineer really measures: an equaliser and a compressor between
//! PRE and POST. One item that cannot be read must never end the whole list.
use super::*;

/// RBJ peaking equaliser, 1 kHz +6 dB, two octaves, both channels.
fn bell() -> impl FnMut(f64, usize) -> f64 {
    let (a, w) = (10_f64.powf(6.0 / 40.0), std::f64::consts::TAU / 48.0);
    let alpha = w.sin() * (std::f64::consts::LN_2 / 2.0 * 2.0 * w / w.sin()).sinh();
    let a0 = 1.0 + alpha / a;
    let b = [
        (1.0 + alpha * a) / a0,
        -2.0 * w.cos() / a0,
        (1.0 - alpha * a) / a0,
    ];
    let c = [-2.0 * w.cos() / a0, (1.0 - alpha / a) / a0];
    let mut state = [[0.0_f64; 2]; 2];
    move |x, channel| {
        let s = &mut state[channel];
        let y = b[0] * x + s[0];
        s[0] = b[1] * x - c[0] * y + s[1];
        s[1] = b[2] * x - c[1] * y;
        y
    }
}

/// Linked RMS compressor: -24 dB, 4:1, 5 ms RMS, 3 ms attack, 100 ms release.
fn linked_compressor() -> impl FnMut([f64; 2]) -> [f64; 2] {
    let pole = |seconds: f64| (-1.0 / (seconds * 48_000.0)).exp();
    let (rms, attack, release) = (pole(0.005), pole(0.003), pole(0.1));
    let (mut power, mut reduction) = (0.0_f64, 0.0_f64);
    move |frame| {
        let now = frame.iter().fold(0.0_f64, |p, x| p.max(x * x));
        power = now + rms * (power - now);
        let over = 10.0 * power.max(1.0e-20).log10() + 24.0;
        let wanted = over.max(0.0) * 0.75;
        let hold = if wanted > reduction { attack } else { release };
        reduction = wanted + hold * (reduction - wanted);
        let gain = 10_f64.powf(-reduction / 20.0);
        frame.map(|x| x * gain)
    }
}

fn chain(equaliser: bool, compressor: bool) -> Box<dyn FnMut([f32; 2]) -> [f32; 2]> {
    let (mut eq, mut comp) = (bell(), linked_compressor());
    Box::new(move |frame| {
        let mut x = frame.map(f64::from);
        if equaliser {
            x = [eq(x[0], 0), eq(x[1], 1)];
        }
        if compressor {
            x = comp(x);
        }
        x.map(|v| v as f32)
    })
}

/// One take without a press; false when POST could not be released in time.
fn returned(daw: &mut Daw, owner: &mut KirinSignalTrialOwner, at: &Prepared) -> bool {
    let raw = owner as *mut KirinSignalTrialOwner;
    daw.captured = 0;
    (0..blocks(1_100)).any(|_| {
        daw.block(raw, at);
        unsafe { kirin_hypha_signal_trial_reclaimed(raw) == 1 }
    })
}

/// Reports in order until the list ends: (ordinal, kind), and whether it finished.
fn through(row: Row, fx: Chain, items: usize) -> (Vec<(u32, u32)>, bool) {
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0;
    }
    daw.fx = Some(fx);
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
    let mut seen = Vec::new();
    loop {
        if !returned(&mut daw, &mut owner, &at) {
            return (seen, false); // POST would stay muted until the output limit
        }
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            seen.push((report.ordinal, report.kind));
            if report.finished == 1 || seen.len() >= items {
                return (seen, report.finished == 1);
            }
        }
        let Some(successor) = following else {
            return (seen, false);
        };
        (owner, at) = (successor, next);
    }
}

fn each(mut f: impl FnMut(f64) -> f64 + Clone + 'static) -> Box<dyn FnMut([f32; 2]) -> [f32; 2]> {
    let mut other = f.clone();
    Box::new(move |[l, r]| [f(f64::from(l)) as f32, other(f64::from(r)) as f32])
}

fn one_pole(hz: f64) -> impl FnMut(f64) -> f64 + Clone {
    let k = 1.0 - (-std::f64::consts::TAU * hz / 48_000.0).exp();
    let mut low = 0.0;
    move |x| {
        low += k * (x - low);
        low
    }
}

/// `n` first-order all-passes: phase only, as crossovers and phase rotators do.
fn rotator(n: usize) -> impl FnMut(f64) -> f64 + Clone {
    let mut state = vec![[0.0_f64; 2]; n];
    move |x| {
        state.iter_mut().fold(x, |x, [before, after]| {
            let y = 0.95 * (*after - x) + *before;
            (*before, *after) = (x, y);
            y
        })
    }
}

/// Look-ahead limiter: 12 dB of drive into a -12 dBFS ceiling.
fn limiter() -> Box<dyn FnMut([f32; 2]) -> [f32; 2]> {
    let mut line = VecDeque::from(vec![[0.0_f32; 2]; 64]);
    let mut gain = 1.0_f32;
    Box::new(move |frame| {
        let hot = frame.map(|x| x * 3.981);
        line.push_back(hot);
        let peak = line.iter().flatten().fold(0.0_f32, |p, x| p.max(x.abs()));
        let wanted = (0.251 / peak.max(1.0e-9)).min(1.0);
        gain = if wanted < gain {
            wanted
        } else {
            gain + 0.0005 * (wanted - gain)
        };
        line.pop_front().unwrap().map(|x| x * gain)
    })
}

/// Two equal second-order Butterworth sections: one side of an LR4 crossover.
fn lr4(hz: f64, high: bool) -> impl FnMut(f64) -> f64 + Clone {
    let w = std::f64::consts::TAU * hz / 48_000.0;
    let alpha = w.sin() * std::f64::consts::FRAC_1_SQRT_2;
    let (a0, edge) = (
        1.0 + alpha,
        if high { 1.0 + w.cos() } else { 1.0 - w.cos() },
    );
    let b = [0.5 * edge, if high { -edge } else { edge }, 0.5 * edge].map(|b| b / a0);
    let c = [-2.0 * w.cos() / a0, (1.0 - alpha) / a0];
    let mut state = [[0.0_f64; 2]; 2];
    move |x| {
        state.iter_mut().fold(x, |x, s| {
            let y = b[0] * x + s[0];
            s[0] = b[1] * x - c[0] * y + s[1];
            s[1] = b[2] * x - c[1] * y;
            y
        })
    }
}

/// Minimum-phase bands, each compressed by itself, as multiband dynamics are.
fn multiband(edges: &'static [f64], ratio: f64) -> impl FnMut(f64) -> f64 + Clone {
    let mut splits: Vec<_> = edges
        .iter()
        .map(|&hz| (lr4(hz, false), lr4(hz, true)))
        .collect();
    let mut power = vec![0.0_f64; edges.len() + 1];
    let hold = (-1.0 / (0.01 * 48_000.0_f64)).exp();
    let mut squeeze = move |band: usize, x: f64| {
        power[band] = x * x + hold * (power[band] - x * x);
        let over = (10.0 * power[band].max(1.0e-20).log10() + 30.0).max(0.0);
        x * 10_f64.powf(over * (1.0 / ratio - 1.0) / 20.0)
    };
    move |x| {
        let (mut rest, mut sum) = (x, 0.0);
        for (band, (low, high)) in splits.iter_mut().enumerate() {
            sum += squeeze(band, low(rest));
            rest = high(rest);
        }
        sum + squeeze(edges.len(), rest)
    }
}

/// Tape flutter: the delay moves by 10 samples, six times a second.
fn flutter() -> impl FnMut(f64) -> f64 + Clone {
    let (mut line, mut at) = (vec![0.0_f64; 64], 0_usize);
    move |x| {
        line[at % 64] = x;
        let turn = std::f64::consts::TAU * 6.0 * at as f64 / 48_000.0;
        let back = 20.0 + 5.0 * turn.sin();
        let (whole, part) = (back as usize, back.fract());
        at += 1;
        let read = |n: usize| line[(at + 127 - n) % 64];
        read(whole) * (1.0 - part) + read(whole + 1) * part
    }
}

/// Hum and hiss of modelled hardware, about -66 dBFS peak.
fn hum_and_hiss() -> impl FnMut(f64) -> f64 + Clone {
    let (mut at, mut seed) = (0_u32, 7_u32);
    move |x| {
        at += 1;
        seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        let hum = (std::f64::consts::TAU * 60.0 * f64::from(at) / 48_000.0).sin();
        x + 3.0e-4 * hum + f64::from(seed as i32) * 1.0e-13
    }
}

type Chain = Box<dyn FnMut([f32; 2]) -> [f32; 2]>;

fn everyday() -> Vec<(&'static str, Chain)> {
    let (mut bass, mut air, mut rumble) = (one_pole(120.0), one_pole(6_000.0), one_pole(30.0));
    let (slow, turn) = (one_pole(20_000.0), rotator(4));
    vec![
        ("equaliser", chain(true, false)),
        ("compressor", chain(false, true)),
        ("equaliser and compressor", chain(true, true)),
        ("limiter", limiter()),
        ("low shelf +9 dB", each(move |x| x + 1.8 * bass(x))),
        ("high shelf +12 dB", each(move |x| x + 3.0 * (x - air(x)))),
        ("low cut", each(move |x| x - rumble(x))),
        ("high cut", each(slow)),
        ("phase rotator", each(turn)),
        ("saturation", each(|x| (4.0 * x).tanh())),
        ("inverted polarity", each(|x| -x)),
        ("-40 dB", each(|x| x * 0.01)),
        ("+18 dB", each(|x| x * 7.943)),
        (
            "wide",
            Box::new(|[l, r]| [1.5 * l - 0.5 * r, 1.5 * r - 0.5 * l]),
        ),
        ("mono", Box::new(|[l, r]| [0.5 * (l + r); 2])),
        ("steep low cut", each(lr4(80.0, true))),
        ("telephone", {
            let (mut low, mut high) = (lr4(300.0, true), lr4(3_000.0, false));
            each(move |x| high(low(x)))
        }),
        ("three bands, flat", each(multiband(&[120.0, 2_000.0], 1.0))),
        ("three bands, 4:1", each(multiband(&[120.0, 2_000.0], 4.0))),
        (
            "five bands, 2:1",
            each(multiband(&[60.0, 250.0, 1_000.0, 4_000.0], 2.0)),
        ),
        ("tape flutter", each(flutter())),
        ("hum and hiss", each(hum_and_hiss())),
        ("reverb", window::reverb()),
    ]
}

/// Known input/output bounds for the first, quiet stage only. This does not
/// advance the production ladder or increase the trial signal.
#[test]
fn quiet_gate_expander_fixture() {
    let x = 10_f32.powf(-60.0 / 20.0);
    for threshold in [-50.0_f32, -40.0, -30.0] {
        let limit = 10_f32.powf(threshold / 20.0);
        let mut gate = each(move |v| if v.abs() < f64::from(limit) { 0.0 } else { v });
        assert_eq!(gate([x, -x]), [0.0, 0.0]);
    }
    for ratio in [2.0_f64, 4.0] {
        let mut fx = each(move |v| {
            let level = 20.0 * v.abs().max(1e-20).log10();
            v * 10_f64.powf(((level + 40.0).min(0.0)) * (ratio - 1.0) / 20.0)
        });
        let y = fx([x, -x])[0];
        let expected = -40.0 - 20.0 * ratio;
        assert!((20.0 * f64::from(y).log10() - expected).abs() < 0.001);
    }
}

/// Full native callback fixture: a silent hard gate must not qualify the quiet
/// stage on either AUTO or SIGNAL. This intentionally reports any existing failure;
/// it never requests a louder stage or bypasses the chain.
#[test]
#[ignore = "native callback safety fixture; run under supervisor on isolated build"]
fn a_closed_gate_does_not_qualify_the_first_trial() {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    for automatic in [1u8, 0] {
        for threshold in [-50.0_f64, -40.0, -30.0] {
            let at = spec(LOGIC_AU);
            let limit = 10.0_f64.powf(threshold / 20.0);
            let mut daw = Daw::new();
            daw.fx = Some(each(move |v| if v.abs() < limit { 0.0 } else { v }));
            let plan = if automatic == 1 {
                None
            } else {
                Some(
                    auto::Journey::compile(
                        &at,
                        -18.0,
                        at.pair.run,
                        NonZeroU64::new(at.pair.plan).unwrap(),
                        48_000,
                        Cell::Single(Family::Sync),
                        false,
                        false,
                    )
                    .unwrap()
                    .0,
                )
            };
            let mut why = 0;
            let mut owner = prepare(
                &at,
                if automatic == 1 { 0 } else { -1_800 },
                automatic,
                None,
                plan,
                &mut why,
            )
            .expect("quiet stage should be available on known route");
            let raw = &mut *owner as *mut KirinSignalTrialOwner;
            let mut pressed = false;
            let mut returned = false;
            for _ in 0..1_100 {
                daw.block(raw, &at);
                if !pressed {
                    pressed = unsafe { kirin_hypha_signal_trial_start(raw, 1, 2_000) == 1 };
                }
                returned = unsafe { kirin_hypha_signal_trial_reclaimed(raw) == 1 };
                if returned {
                    break;
                }
            }
            assert!(
                pressed && daw.emitted_peak > 0.0 && daw.emitted_peak <= 0.0011,
                "quiet stage amplitude changed"
            );
            if returned {
                assert!(
                    next_stage(&mut owner, &successor(&at), WitnessObservation::Unobserved)
                        .is_none(),
                    "closed gate qualified a louder stage"
                );
            }
            eprintln!(
                "mode {automatic} threshold {threshold}: returned={returned}, PRE peak={}",
                daw.emitted_peak
            );
        }
    }
}

/// The result that says "sent, but not readable behind this chain".
const UNREAD: u32 = 48;

#[test]
fn an_equaliser_and_a_compressor_do_not_end_auto() {
    // The loud pink noise of item 4 follows its quiet marker without a gap.
    for (equaliser, compressor) in [(true, false), (false, true), (true, true)] {
        let (seen, _) = through(LOGIC_AU, chain(equaliser, compressor), 5);
        assert_eq!(seen.len(), 5, "{equaliser} {compressor}: {seen:?}");
        assert!(seen.iter().all(|r| r.1 != UNREAD), "{seen:?}");
    }
}

#[test]
#[ignore = "the whole AUTO list behind 23 chains: run with --release"]
fn no_everyday_plug_in_ends_auto() {
    let mut ended = Vec::new();
    let mut run = |row: Row, (name, fx): (&'static str, Chain)| {
        // The confirmation ladder panics by itself when a pilot is refused.
        let run = std::panic::catch_unwind(AssertUnwindSafe(|| through(row, fx, usize::MAX)));
        let (seen, finished) = run.unwrap_or_default();
        let unread: Vec<_> = seen.iter().filter(|r| r.1 == UNREAD).map(|r| r.0).collect();
        eprintln!(
            "{name}: {} results, unread {unread:?}, finished {finished}",
            seen.len()
        );
        // Tape flutter leaves no repeatable phase: left, right, mid, side and alias.
        let without_phase: &[u32] = if name == "tape flutter" {
            &[27, 28, 29, 30, 31]
        } else {
            &[]
        };
        if !finished || unread.iter().any(|item| !without_phase.contains(item)) {
            ended.push((name, seen.last().copied(), unread));
        }
    };
    for named in everyday() {
        run(LOGIC_AU, named);
    }
    for row in [WINDOWS[0], WINDOWS[2]] {
        run(
            row,
            ("Windows, equaliser and compressor", chain(true, true)),
        );
        run(row, ("Windows, hum and hiss", each(hum_and_hiss())));
    }
    assert!(ended.is_empty(), "ended early or unread: {ended:?}");
}

#[path = "measure_auto_added_tests.rs"]
mod added_points;
#[path = "measure_auto_truth_tests.rs"]
mod auto_truth;

#[path = "measure_auto_plugin_chain_grid_tests.rs"]
mod grid;

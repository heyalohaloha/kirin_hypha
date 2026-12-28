//! The chain is changed while AUTO is stopped. The reference step cannot see a
//! threshold, so no value or line may take items from both sides of the stop.
use super::*;
use std::collections::BTreeMap;

type Change = fn([f32; 2]) -> [f32; 2];
/// Acts above -18 dBFS only: the -60 dBFS reference step does not move.
fn threshold([l, r]: [f32; 2]) -> [f32; 2] {
    let f = |x: f32| x.abs().min(0.125 + (x.abs() - 0.125).max(0.) * 0.25) * x.signum();
    [f(l), f(r)]
}
fn gain([l, r]: [f32; 2]) -> [f32; 2] {
    [l * 0.9, r * 0.9]
}
/// Steady noise below the return check (-100 dBFS): the silent return then has a floor to read.
fn noisy(change: Change) -> impl FnMut([f32; 2]) -> [f32; 2] {
    let mut state = 0x2545_f491_u32;
    move |frame| {
        let [l, r] = change(frame);
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        let n = (state as f32 / u32::MAX as f32 - 0.5) * 6.0e-6;
        [l + n, r + n]
    }
}

// The continued trial is numbered far ahead: take numbers are never reused.
struct Joined {
    by_item: BTreeMap<u32, u64>,
    current: u64,
    earlier: Vec<u64>,
    restarted: bool,
    json: serde_json::Value,
}

/// Stops once `cut` items are done, changes the chain, and continues until
/// `until` (or the end of the list).
fn changed(instance: &str, run: u64, full: bool, cut: u32, change: Change, until: u32) -> Joined {
    let row = LOGIC_AU;
    let mut journal = None;
    let mut first = daw(row);
    first.full = full;
    if full {
        first.fx = Some(Box::new(noisy(|frame| frame)));
    }
    let (mut owner, mut spec, _) = ladder_into_body(&mut first, at(row, instance, run), 1, None);
    let mut passed = 0;
    while passed < cut {
        (_, owner, spec, _, passed) = items(&mut first, owner, spec, 1, &mut journal);
        if passed > 160 {
            eprintln!("DBG1 passed={passed}");
        }
    }
    assert_eq!(passed, cut);
    stop(&mut first, owner, &spec, false);
    let mut second = daw(row);
    second.full = full;
    second.fx = Some(if full {
        Box::new(noisy(change))
    } else {
        Box::new(change)
    });
    let (mut owner, mut spec, _) = {
        let _wanted = Wanted::arm(true);
        ladder_into_body(&mut second, at(row, instance, run + 5_000), 1, None)
    };
    let mut restarted = false;
    let mut done;
    loop {
        second.take(&mut owner, &spec, None);
        heard(&mut owner, &spec);
        let next = successor(&spec);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            assert_eq!(report.session, run, "the same list");
            restarted |= report.gaps >> 31 == 1;
            done = report.measured + report.missing;
            eprintln!(
                "DBG2 ord={} kind={} done={done}",
                report.ordinal, report.kind
            );
            let finished = report.finished == 1;
            save(&mut owner, &mut journal);
            if finished || done >= until {
                break;
            }
        }
        eprintln!("DBG3 following={}", following.is_some());
        owner = following.expect("AUTO stopped early");
        spec = next;
    }
    assert!(done >= cut.min(until));
    let file = journal.unwrap();
    let (current, earlier, by_item) = runs_in(&file);
    let saved = file.export("continued", 1, &[]).expect("a file");
    Joined {
        json: serde_json::from_slice(&saved.json).unwrap(),
        by_item,
        current,
        earlier,
        restarted,
    }
}

/// Items from `head` on are all from the continued trial, older ones untouched.
fn split(j: &Joined, run: u64, head: u32) {
    assert!(!j.restarted);
    assert_eq!((j.current, j.earlier.clone()), (run + 5_000, vec![run]));
    for (&item, &from) in &j.by_item {
        let expected = if item < head { run } else { run + 5_000 };
        assert_eq!(from, expected, "item {item}");
    }
}

// Quick: Gain 5-13, Static 14-21, ATTACK/RELEASE 22, CPU 34.
#[test]
fn a_cut_inside_the_static_curve_measures_the_curve_again() {
    split(
        &changed("aa000021", 31_000, false, 17, threshold, 22),
        31_000,
        14,
    );
}

#[test]
fn a_cut_before_the_times_measures_the_curve_and_the_times_again() {
    split(
        &changed("aa000022", 33_000, false, 21, threshold, 22),
        33_000,
        14,
    );
}

#[test]
fn a_cut_after_the_silent_floor_measures_the_floor_again() {
    // Full: NoiseFloor 168, THD+N 169.
    let j = changed("aa000023", 35_000, true, 168, threshold, 169);
    split(&j, 35_000, 168);
}

/// (run of Pink, run cited by CPU) in the saved file.
fn pink_and_cpu(j: &Joined) -> (u64, u64) {
    let run = |item: &str| j.json["completed"][item]["evidence"][0]["point"]["run"].as_u64();
    // The value itself is the reading of the trial it names.
    let cpu = run("34").expect("CPU");
    let median = j.json["completed"]["34"]["values"][0].as_f64().unwrap();
    assert!((median - (cpu / 1_000) as f64 / 100.).abs() < 1e-9);
    (run("4").expect("Pink"), cpu)
}

#[test]
fn a_cpu_reading_of_one_trial_keeps_that_trials_number() {
    // Stopped inside the gain grid: Pink was finished in the earlier trial.
    let j = changed("aa000024", 37_000, false, 7, threshold, u32::MAX);
    split(&j, 37_000, 5);
    assert_eq!(pink_and_cpu(&j), (37_000, 37_000));
}

#[test]
fn a_cut_during_pink_never_mixes_two_trials_in_cpu() {
    let j = changed("aa000026", 41_000, false, 3, threshold, u32::MAX);
    split(&j, 41_000, 4);
    assert_eq!(pink_and_cpu(&j), (46_000, 46_000));
}

/// Steady noise well above a 0.1 dB change of the loudest sample: the 1 kHz
/// band stays, so the list continues.
#[test]
fn noise_in_the_chain_does_not_start_the_list_over() {
    fn hiss([l, r]: [f32; 2]) -> [f32; 2] {
        thread_local!(static STATE: std::cell::Cell<u32> = const { std::cell::Cell::new(7) });
        let n = STATE.with(|s| {
            let mut x = s.get();
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            s.set(x);
            (x as f32 / u32::MAX as f32 - 0.5) * 4.0e-5
        });
        // Only while the signal plays: the silence checks still see silence.
        if l == 0. && r == 0. {
            [l, r]
        } else {
            [l + n, r + n]
        }
    }
    let j = changed("aa000027", 43_000, false, 12, hiss, 16);
    assert!(!j.restarted);
}

#[test]
fn another_gain_starts_the_list_over() {
    let run = 39_000;
    let j = changed("aa000025", run, false, 12, gain, 16);
    assert!(j.restarted);
    assert_eq!((j.current, j.earlier.clone()), (run + 5_000, vec![]));
    assert!(j.by_item.values().all(|&r| r == run + 5_000));
}

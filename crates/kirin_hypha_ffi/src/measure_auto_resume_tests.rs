//! Stop in the middle of AUTO, then continue: the same list, the same values,
//! every safety level again, and nothing for a changed setup.
use super::super::super::super::native::kirin_hypha_signal_pre_rt_invalidate;
use super::super::super::native::{
    kirin_hypha_signal_trial_end_cause, kirin_hypha_signal_trial_may_release,
    kirin_hypha_signal_trial_release_tail, kirin_hypha_signal_trial_service,
    kirin_hypha_signal_trial_start, kirin_hypha_signal_trial_stop,
    kirin_hypha_signal_trial_user_stop,
};
use super::auto::resume::{kirin_hypha_auto_parked, Wanted};
use super::*;
use crate::measure_display_ffi::auto_file;
use kirin_measure::measure_auto_inventory::session::bundle::file::{Journal, Part, Receipt};

#[allow(improper_ctypes)] // opaque pointer only
extern "C" {
    fn kirin_hypha_auto_take_part(owner: *mut KirinSignalTrialOwner) -> *mut std::ffi::c_void;
}

/// What the display owner does with each delivered item: one journal across the stop.
fn save(owner: &mut KirinSignalTrialOwner, journal: &mut Option<Journal>) {
    let raw = unsafe { kirin_hypha_auto_take_part(owner) };
    assert!(!raw.is_null(), "a delivered item carries its file part");
    let (part, receipt) = *unsafe { Box::from_raw(raw.cast::<(Part, Receipt)>()) };
    if journal.is_none() {
        *journal = part.begin();
    }
    let ordinal = receipt.ordinal;
    assert!(
        journal.as_mut().unwrap().append(part, receipt).is_some(),
        "item {ordinal} joins the file"
    );
}

fn at(row: Row, instance: &str, run: u64) -> Prepared {
    let mut spec = spec(row);
    spec.pair.post = endpoint(row, 1, POST_PROJECT, instance);
    spec.pair.run = run;
    spec.pair.take = run + 1;
    spec
}

fn daw(row: Row) -> Daw {
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0;
    }
    daw
}

type Item = (u32, u32, u64); // ordinal, kind, value bits

/// What Kirin OS checks: every item from one run, and that run named by the context.
fn runs_in(journal: &Journal) -> (u64, Vec<u64>, std::collections::BTreeMap<u32, u64>) {
    let saved = journal.export("continued", 1, &[]).expect("a file");
    let json: serde_json::Value = serde_json::from_slice(&saved.json).unwrap();
    let context = &json["context"];
    let current = context["run"].as_u64().unwrap();
    let earlier: Vec<u64> = context["resumed_runs"]
        .as_array()
        .map(|list| {
            assert!(!list.is_empty(), "left out, never empty");
            for r in list {
                assert_eq!(r["pair_epoch"], context["pair_epoch"]);
            }
            list.iter().map(|r| r["run"].as_u64().unwrap()).collect()
        })
        .unwrap_or_default();
    assert!(!earlier.contains(&current));
    let known = |run: u64| run == current || earlier.contains(&run);
    let mut by_item = std::collections::BTreeMap::new();
    for (key, item) in json["completed"].as_object().unwrap() {
        assert!(
            key.bytes().all(|b| b.is_ascii_digit()) && (key.len() == 1 || !key.starts_with('0')),
            "noncanonical item ordinal: {key}"
        );
        let ordinal: u32 = key.parse().unwrap();
        for edge in item["evidence"].as_array().unwrap() {
            let run = edge["point"]["run"].as_u64().unwrap();
            assert!(known(run), "item {ordinal}: run {run}");
            if edge["point"]["ordinal"].as_u64() == Some(u64::from(ordinal)) {
                assert_eq!(*by_item.entry(ordinal).or_insert(run), run);
            }
        }
    }
    for report in json["reports"].as_object().unwrap().values() {
        assert!(known(report["session"].as_u64().unwrap()));
        assert_eq!(report["pair_epoch"], context["pair_epoch"]);
    }
    let row = saved.csv.lines().nth(1).unwrap();
    assert_eq!(row.contains(",resumed_runs,count,"), !earlier.is_empty());
    (current, earlier, by_item)
}

/// What the load observer reports for a take. Only Pink keeps it; the median
/// names the trial, so a CPU value shows which trial's callbacks it came from.
fn heard(owner: &mut KirinSignalTrialOwner, spec: &Prepared) {
    // The observer reports the callbacks that ran, not the device buffer.
    let (frames, rate) = (spec.pair.pre.host.frames, spec.pair.pre.host.rate);
    let window = 4 * u64::from(rate);
    let ms = (spec.pair.run / 1_000) as f64 / 100.;
    let load = kirin_measure::measure_processing_load::ProcessingLoadSummary {
        observations: kirin_measure::measure_processing_load::auto_cpu_expected_blocks(
            window, frames,
        )
        .unwrap(),
        frames,
        sample_rate_hz: rate,
        median_ms: ms,
        p99_ms: ms,
        median_budget_percent: ms,
        p99_budget_percent: ms,
    };
    if let Some(journey) = owner.product.as_mut().unwrap().phase.journey.as_mut() {
        journey.note_timing(spec.pair.take, window, Ok(load));
    }
}

/// Takes body items until `count` results, returning them and the live owner.
fn items(
    daw: &mut Daw,
    mut owner: Box<KirinSignalTrialOwner>,
    mut spec: Prepared,
    count: usize,
    journal: &mut Option<Journal>,
) -> (Vec<Item>, Box<KirinSignalTrialOwner>, Prepared, u64, u32) {
    let (mut seen, mut session, mut passed) = (Vec::new(), 0, 0);
    while seen.len() < count {
        daw.take(&mut owner, &spec, None);
        heard(&mut owner, &spec);
        let next = successor(&spec);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            seen.push((report.ordinal, report.kind, report.value.to_bits()));
            session = report.session;
            passed = report.measured + report.missing;
            save(&mut owner, journal);
        }
        owner = following.expect("AUTO stopped early");
        spec = next;
    }
    (seen, owner, spec, session, passed)
}

/// The user's Stop in the middle of an item, with or without PRE still running.
fn stop(daw: &mut Daw, mut owner: Box<KirinSignalTrialOwner>, spec: &Prepared, pre_gone: bool) {
    daw.emitted_peak = 0.;
    for _ in 0..3000 {
        daw.block(&mut *owner, spec);
        if daw.emitted_peak > 0. {
            break;
        }
    }
    unsafe { kirin_hypha_signal_trial_stop(&mut *owner) };
    if pre_gone {
        daw.pre_suspended = true;
        unsafe { kirin_hypha_signal_pre_rt_invalidate(kirin_hypha_signal_trial_pre(&*owner)) };
    }
    for _ in 0..3000 {
        daw.block(&mut *owner, spec);
        if daw.last.1 == 0 {
            break;
        }
        unsafe { kirin_hypha_signal_trial_release_tail(&*owner) };
    }
    assert_eq!(daw.last.1, 0, "POST returned before the trial is let go");
    daw.pre_suspended = false;
}

fn check(row: Row, instance: &str, run: u64, pre_gone: bool) {
    // The uninterrupted list is the reference.
    let mut whole = daw(row);
    let other = format!("{instance}w");
    let (owner, spec, _) = ladder_into_body(&mut whole, at(row, &other, run + 1000), 1, None);
    let (reference, ..) = items(&mut whole, owner, spec, 12, &mut None);

    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, at(row, instance, run), 1, None);
    let mut journal = None;
    let (before, owner, spec, session, passed) = items(&mut first, owner, spec, 3, &mut journal);
    assert_eq!(session, run);
    assert_eq!(
        kirin_hypha_auto_parked(run),
        0,
        "a running list is not parked"
    );
    stop(&mut first, owner, &spec, pre_gone);
    assert_eq!(kirin_hypha_auto_parked(run), passed);

    // A new offer: new preparation, clock, run and take numbers.
    let mut again = at(row, instance, run + 500);
    again.preparation += 1;
    again.pair.clock += 1;
    let mut changed = again;
    changed.pair.pre.host.buffer += 1;
    changed.pair.post.host.buffer += 1;
    let mut why = 0;
    {
        let _wanted = Wanted::arm(true);
        assert!(
            prepare(&changed, 0, 1, None, None, &mut why).is_none(),
            "another buffer"
        );
    }
    let mut second = daw(row);
    let (owner, spec, _) = {
        // Armed for the first safety level only, as the request is.
        let _wanted = Wanted::arm(true);
        ladder_into_body(&mut second, again, 1, None)
    };
    let (after, owner, _, continued, total) = items(&mut second, owner, spec, 9, &mut journal);
    let file = journal.as_ref().unwrap();
    let (current, earlier, by_item) = runs_in(file);
    assert_eq!(
        (current, earlier),
        (run + 500, vec![run]),
        "one continuation"
    );
    // The item cut by the stop is measured again from its first take.
    assert_eq!(by_item[&passed], run);
    assert_eq!(by_item[&(passed + 1)], run + 500);
    assert_eq!(continued, run, "the same list");
    assert!(total > passed, "counted on from {passed}, got {total}");
    assert_eq!(
        journal.unwrap().passed(),
        total as usize,
        "the file continued too"
    );
    let joined: Vec<Item> = before.iter().chain(&after).copied().collect();
    // The noise of one item is seeded by the run number, which the reference does not share.
    let close = |a: &Item, b: &Item| {
        (a.0, a.1) == (b.0, b.1) && (f64::from_bits(a.2) - f64::from_bits(b.2)).abs() < 1e-6
    };
    assert!(
        joined.len() == reference.len() && joined.iter().zip(&reference).all(|(a, b)| close(a, b)),
        "not as without the stop: {joined:?} {reference:?}"
    );
    drop(owner);
}

/// The offer is refused where Rust cannot show it is the same setup; the same
/// changed setup is accepted as a new list.
fn refused_to_continue(
    instance: &str,
    run: u64,
    before: fn(&mut Prepared),
    after: fn(&mut Prepared),
) {
    let row = LOGIC_AU;
    let mut spec = at(row, instance, run);
    before(&mut spec);
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, spec, 1, None);
    let (_, owner, spec, ..) = items(&mut first, owner, spec, 2, &mut None);
    stop(&mut first, owner, &spec, false);
    let mut again = at(row, instance, run + 500);
    before(&mut again);
    again.preparation += 1;
    again.pair.clock += 1;
    let mut changed = again;
    after(&mut changed);
    let mut why = 0;
    {
        let _wanted = Wanted::arm(true);
        assert!(prepare(&changed, 0, 1, None, None, &mut why).is_none());
    }
    {
        let _wanted = Wanted::arm(true);
        assert!(prepare(&again, 0, 1, None, None, &mut why).is_some());
    }
}

#[test]
fn another_route_is_not_continued() {
    refused_to_continue(
        "aa000008",
        21_000,
        |_| (),
        |s| {
            for side in [&mut s.pair.pre, &mut s.pair.post] {
                (side.route, side.topology) = (1, 5);
            }
        },
    );
}

#[test]
fn a_device_buffer_chosen_again_is_not_continued() {
    fn confirmed(s: &mut Prepared, number: u64) {
        for side in [&mut s.pair.pre, &mut s.pair.post] {
            side.host.device_identity = (1 << 63) | number;
        }
    }
    refused_to_continue("aa000009", 23_000, |s| confirmed(s, 1), |s| confirmed(s, 2));
}

#[test]
fn stopped_logic_auto_continues_after_the_last_measured_item() {
    check(LOGIC_AU, "aa000001", 7_000, false);
}

#[test]
fn stopped_windows_auto_continues_after_the_last_measured_item() {
    check(WINDOWS[0], "aa000002", 9_000, false);
    check(WINDOWS[2], "aa000003", 11_000, true);
}

#[test]
fn three_continuations_name_every_earlier_run() {
    let (row, run) = (LOGIC_AU, 19_000);
    let mut journal = None;
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, at(row, "aa000007", run), 1, None);
    let (_, owner, spec, ..) = items(&mut first, owner, spec, 2, &mut journal);
    let (current, earlier, _) = runs_in(journal.as_ref().unwrap());
    assert_eq!((current, earlier), (run, vec![]), "no continuation");
    let mut live = (first, owner, spec);
    for n in 1..=3 {
        let (mut old, owner, spec) = live;
        stop(&mut old, owner, &spec, false);
        let mut next = daw(row);
        let (owner, spec, _) = {
            let _wanted = Wanted::arm(true);
            ladder_into_body(&mut next, at(row, "aa000007", run + 500 * n), 1, None)
        };
        let (_, owner, spec, ..) = items(&mut next, owner, spec, 2, &mut journal);
        live = (next, owner, spec);
    }
    let (current, earlier, by_item) = runs_in(journal.as_ref().unwrap());
    assert_eq!(current, run + 1500);
    // Each stop fell inside the gain grid, so the grid began again each time
    // and the third trial's grid items left the file with it.
    assert_eq!(earlier, vec![run, run + 500]);
    assert!(by_item.len() >= 5);
}

#[test]
fn a_new_start_without_a_request_measures_from_the_beginning() {
    let row = LOGIC_AU;
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, at(row, "aa000004", 13_000), 1, None);
    let (before, owner, spec, ..) = items(&mut first, owner, spec, 2, &mut None);
    stop(&mut first, owner, &spec, false);
    let mut second = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut second, at(row, "aa000004", 14_000), 1, None);
    let (fresh, _owner, _, session, _) = items(&mut second, owner, spec, 2, &mut None);
    assert_eq!(session, 14_000);
    let keys = |v: &[Item]| v.iter().map(|i| (i.0, i.1)).collect::<Vec<_>>();
    assert_eq!(keys(&fresh), keys(&before));
}

#[test]
#[ignore = "a stop in the middle of the whole Quick list, then to its end: run with --release"]
fn a_continued_list_reaches_its_end() {
    for (row, instance, run) in [
        (LOGIC_AU, "aa000005", 15_000),
        (WINDOWS[0], "aa000006", 17_000),
    ] {
        let mut journal = None;
        let mut first = daw(row);
        let (owner, spec, _) = ladder_into_body(&mut first, at(row, instance, run), 1, None);
        let (_, owner, spec, ..) = items(&mut first, owner, spec, 20, &mut journal);
        stop(&mut first, owner, &spec, false);
        let mut second = daw(row);
        let (mut owner, mut spec, _) = {
            let _wanted = Wanted::arm(true);
            ladder_into_body(&mut second, at(row, instance, run + 500), 1, None)
        };
        let mut finished = false;
        while !finished {
            second.take(&mut owner, &spec, None);
            let next = successor(&spec);
            let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
            if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
                assert_eq!(report.session, run);
                // The stop fell inside the static curve, so the list went back.
                assert!(report.measured + report.missing >= 13);
                finished = report.finished == 1;
                if finished {
                    assert_eq!(report.measured + report.missing, report.total);
                }
                save(&mut owner, &mut journal);
            }
            if !finished {
                owner = following.expect("AUTO stopped early");
                spec = next;
            }
        }
        drop(owner);
        assert_eq!(
            kirin_hypha_auto_parked(run),
            0,
            "a finished list is not offered again"
        );
    }
}

#[path = "measure_auto_resume_mix_tests.rs"]
mod mix;

#[path = "measure_auto_step_cost_tests.rs"]
mod step_cost;
#[path = "measure_auto_window_compare_tests.rs"]
mod window_compare;

include!("measure_auto_resume_offer_tests.rs");

#[path = "measure_auto_n1875_stereo_tests.rs"]
mod n1875_stereo;
include!("measure_auto_wait_expiry_tests.rs");
include!("measure_auto_resume_restart_tests.rs");

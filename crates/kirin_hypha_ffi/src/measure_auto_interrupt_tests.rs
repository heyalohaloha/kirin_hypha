use super::super::super::super::native::kirin_hypha_signal_pre_rt_invalidate;
use super::super::super::native::{
    kirin_hypha_signal_trial_release_tail, kirin_hypha_signal_trial_stop,
};
use super::*;

#[path = "measure_auto_plugin_chain_tests.rs"]
mod plugin_chain;

#[test]
fn right_body_rejects_hot_left_sync_only() {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    for gain in [1.0, 9.99, 10., 10_f32.powf(24.0 / 20.0)] {
        let at = spec(LOGIC_AU);
        let (program, _) = auto::Journey::compile(
            &at,
            -18.,
            at.pair.run,
            NonZeroU64::new(at.pair.plan).unwrap(),
            48000,
            Cell::Single(Family::Right),
            true,
            false,
        )
        .unwrap();
        let table = &program.tables[0];
        let peak = |s: &[f32]| s.iter().fold(0_f32, |p, x| p.max(x.abs()));
        let db = |s: &[f32]| 20. * peak(s).log10();
        assert!((db(table.samples()) + 60.).abs() < 0.1);
        assert!((db(table.right_samples().unwrap()) + 18.).abs() < 0.1);
        let mut daw = Daw::new();
        let (mut owner, at, _) = ladder_into_body(&mut daw, at, 0, Some(program));
        daw.left_gain = gain;
        daw.take(&mut owner, &at, None);
        let following = next_stage(&mut owner, &successor(&at), WitnessObservation::Unobserved);
        assert_eq!(following.is_some(), gain < 10.0, "left sync gain {gain}");
    }
}

#[test]
fn windows_auto_interruptions_release_after_tail() {
    for (fault, row) in [(0, WINDOWS[0]), (1, WINDOWS[1]), (2, WINDOWS[2])] {
        let mut daw = Daw::new();
        if stopped_pair(row) {
            daw.render = 0;
        }
        let (mut owner, at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
        daw.captured = 0;
        daw.emitted_peak = 0.;
        for _ in 0..3000 {
            daw.block(&mut *owner, &at);
            if daw.emitted_peak > 0. {
                break;
            }
        }
        assert!(daw.emitted_peak > 0. && daw.last.1 == 1);
        match fault {
            0 => {
                daw.ns += 300_000_000;
                daw.render += 14400;
            }
            1 => unsafe { kirin_hypha_signal_trial_stop(&mut *owner) },
            _ => daw.prepare += 1,
        }
        let mut tail = false;
        for _ in 0..3000 {
            daw.block(&mut *owner, &at);
            assert_eq!(daw.last.0, 0, "PRE after fault {fault}");
            if daw.last.1 == 0 {
                break;
            }
            if daw.last.1 == 2 {
                tail = true;
                unsafe {
                    kirin_hypha_signal_trial_release_tail(&*owner);
                }
            }
        }
        assert!(
            tail && daw.last.1 == 0,
            "fault {fault} tail={tail} last={:?}",
            daw.last
        );
        daw.probe_a = true;
        daw.block(&mut *owner, &at);
        assert_eq!(daw.last, (0, 0));
        assert!(next_stage(&mut owner, &successor(&at), WitnessObservation::Unobserved).is_none());
    }
}

// A host may suspend PRE alone after an interruption. Its port then never returns
// the stopped receipt, so neither waiting nor the menu release can free POST until
// the control side retires PRE (signal/ProductPair.h does, after one silent second).
#[test]
fn suspended_pre_must_be_retired_before_post_can_release() {
    for row in [WINDOWS[0], WINDOWS[2]] {
        let mut daw = Daw::new();
        if stopped_pair(row) {
            daw.render = 0;
        }
        let (mut owner, at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
        daw.captured = 0;
        daw.emitted_peak = 0.;
        for _ in 0..3000 {
            daw.block(&mut *owner, &at);
            if daw.emitted_peak > 0. {
                break;
            }
        }
        assert!(daw.emitted_peak > 0.);
        unsafe { kirin_hypha_signal_trial_stop(&mut *owner) };
        daw.pre_suspended = true;
        for _ in 0..3000 {
            daw.block(&mut *owner, &at);
            assert_eq!(unsafe { kirin_hypha_signal_trial_release_tail(&*owner) }, 0);
            assert_ne!(daw.last.1, 0, "POST returned without a PRE receipt");
        }
        unsafe { kirin_hypha_signal_pre_rt_invalidate(kirin_hypha_signal_trial_pre(&*owner)) };
        for _ in 0..3000 {
            daw.block(&mut *owner, &at);
            if daw.last.1 == 0 {
                break;
            }
            unsafe { kirin_hypha_signal_trial_release_tail(&*owner) };
        }
        assert_eq!(daw.last.1, 0, "release after PRE was retired");
        assert_eq!(unsafe { kirin_hypha_signal_trial_reclaimed(&*owner) }, 1);
    }
}

// The host releases its driver: neither side is called for a long while, the control
// side has withdrawn the trial, and processing returns with a clock jump, with or
// without a new preparation, and with PRE back or still suspended.
#[test]
fn release_works_after_processing_stopped_entirely() {
    for row in WINDOWS {
        for reprepare in [false, true] {
            for pre_back in [true, false] {
                let mut daw = Daw::new();
                if stopped_pair(row) {
                    daw.render = 0;
                }
                let (mut owner, at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
                daw.captured = 0;
                daw.emitted_peak = 0.;
                for _ in 0..3000 {
                    daw.block(&mut *owner, &at);
                    if daw.emitted_peak > 0. {
                        break;
                    }
                }
                assert!(daw.emitted_peak > 0.);
                unsafe { kirin_hypha_signal_trial_stop(&mut *owner) };
                daw.ns += 40_000_000_000;
                daw.render += 1_920_000;
                if reprepare {
                    daw.prepare += 1;
                    daw.render = 0;
                }
                daw.pre_suspended = !pre_back;
                if !pre_back {
                    unsafe {
                        kirin_hypha_signal_pre_rt_invalidate(kirin_hypha_signal_trial_pre(&*owner));
                    }
                }
                for _ in 0..3000 {
                    daw.block(&mut *owner, &at);
                    assert_eq!(daw.last.0, 0, "PRE after the gap");
                    if daw.last.1 == 0 {
                        break;
                    }
                    unsafe { kirin_hypha_signal_trial_release_tail(&*owner) };
                }
                let case = (row.executable, reprepare, pre_back);
                assert_eq!(daw.last.1, 0, "no release {case:?}");
                assert_eq!(
                    unsafe { kirin_hypha_signal_trial_reclaimed(&*owner) },
                    1,
                    "{case:?}"
                );
            }
        }
    }
}

/// One body take whose host callback comes `late` once, in the middle of the test
/// sound: why it was withdrawn (0 when it was read) and whether AUTO goes on.
fn take_with_one_late_callback(row: Row, late: u64) -> (u8, bool) {
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0;
    }
    let (mut owner, at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
    let raw: *mut KirinSignalTrialOwner = &mut *owner;
    (daw.captured, daw.speaker) = (0, speaker::Speaker::default());
    let mut sent = 0;
    for _ in 0..3_000 {
        daw.block(raw, &at);
        if daw.last.0 != 0 {
            sent += 1;
            daw.ns += if sent == 2 { late } else { 0 };
        }
        let why = unsafe { status::kirin_hypha_product_withdrawn(raw) };
        let why = if why == 3 { 0 } else { why }; // read; the tail is still coming back
        assert!(why == 0 || sent >= 2, "withdrawn before the late callback");
        if why != 0 {
            assert!(daw.speaker.muted && daw.speaker.heard == 0.0);
            return (why, false);
        }
        if unsafe { kirin_hypha_signal_trial_reclaimed(raw) } == 1 {
            assert!(sent > 2, "the test sound ended before the late callback");
            let quiet = WitnessObservation::Unobserved;
            return (0, next_stage(&mut owner, &successor(&at), quiet).is_some());
        }
    }
    panic!("{late} ns late: neither read nor withdrawn");
}

#[test]
fn a_host_callback_that_comes_late_does_not_lose_the_take() {
    for row in [LOGIC_AU, WINDOWS[0], WINDOWS[2]] {
        for late in [0, 25_000_000, 60_000_000, 75_000_000] {
            assert_eq!(
                take_with_one_late_callback(row, late),
                (0, true),
                "{} {late} ns",
                row.executable
            );
        }
        // The next callback is then 100 ms or more away: the take is lost, and POST is told at once.
        assert_eq!(take_with_one_late_callback(row, 120_000_000), (1, false));
    }
}

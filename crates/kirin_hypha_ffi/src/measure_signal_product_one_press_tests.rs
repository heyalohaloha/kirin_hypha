//! When one press reaches the body: the route's own master Hypha proves the
//! first pilot silent and POST has verified a single output.
use super::*;

/// The route tool's own mark: PRE and POST agree on one known topology, and POST's track
/// was read as the one way out.
fn routed(row: super::super::Row, pre: (u8, u64), post: (u8, u64)) -> Prepared {
    let mut at = spec(row);
    (at.pair.pre.route, at.pair.pre.topology) = pre;
    (at.pair.post.route, at.pair.post.topology) = post;
    at.pair.post.wired = 1;
    at
}

/// SIGNAL's own program at the ceiling. AUTO brings its list by itself.
fn signal(at: &Prepared, limit: i16) -> body::FixedProgram {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    auto::Journey::compile(
        at,
        f64::from(limit) / 100.0,
        at.pair.run,
        NonZeroU64::new(at.pair.plan).unwrap(),
        48_000,
        Cell::Single(Family::Sync),
        false,
        false,
    )
    .unwrap_or_else(|why| panic!("no SIGNAL program at {limit}: {why:?}"))
    .0
}

/// Runs one journey with one observation per pilot (the last one repeats).
/// Returns the pilots that asked for a press and whether the body was reached.
fn asked(at: Prepared, limit: i16, automatic: u8, seen: &[WitnessObservation]) -> (Vec<u32>, bool) {
    let (mut daw, mut why, mut at) = (Daw::new(), 0, at);
    if at.pair.pre.host.clock_source == kirin_measure::CaptureClockSource::StoppedPair as u8 {
        daw.render = 0;
    }
    let plan = (automatic == 0).then(|| signal(&at, limit));
    let mut owner = prepare(&at, limit, automatic, None, plan, &mut why)
        .unwrap_or_else(|| panic!("first stage refused: {why}"));
    let (mut presses, mut pilots) = (Vec::new(), 0_u32);
    loop {
        let product = owner.product.as_ref().unwrap();
        if matches!(product.phase.schedule, Schedule::Body(_)) {
            assert_eq!(product.continuation(), presses.len() as u64);
            return (presses, true);
        }
        // Nothing louder than the ceiling, and never a step without its proof.
        assert!(product.binding.trial().peak_cdbfs <= limit);
        pilots += 1;
        let asks = product.continuation() == 0;
        if asks {
            presses.push(pilots);
        }
        daw.take(&mut owner, &at, asks.then_some(presses.len() as u64));
        let next = successor(&at);
        let index = (pilots as usize - 1).min(seen.len() - 1);
        let Some(following) = next_stage(&mut owner, &next, seen[index]) else {
            return (presses, false);
        };
        (owner, at) = (following, next);
    }
}

const QUIET: WitnessObservation = WitnessObservation::Quiet;
const UNSEEN: WitnessObservation = WitnessObservation::Unobserved;
const KNOWN: (u8, u64) = (1, 77);

#[test]
fn a_silent_master_on_a_known_route_takes_one_press() {
    for automatic in [0, 1] {
        let limit = if automatic == 1 { 0 } else { -1_800 };
        let at = routed(LOGIC_AU, KNOWN, KNOWN);
        assert_eq!(asked(at, limit, automatic, &[QUIET]), (vec![1], true));
    }
}

#[test]
fn losing_the_silent_master_after_one_press_stops_every_later_pilot() {
    for lost in [
        UNSEEN,
        WitnessObservation::Unsynchronised,
        WitnessObservation::Heard,
        WitnessObservation::Invalid,
    ] {
        for pilot in 2..=7 {
            let mut seen = vec![QUIET; pilot - 1];
            seen.push(lost);
            let at = routed(LOGIC_AU, KNOWN, KNOWN);
            assert_eq!(asked(at, 0, 1, &seen), (vec![1], false), "pilot {pilot}");
        }
    }
}

#[test]
fn anything_less_than_a_silent_master_on_a_known_route_asks_twice() {
    // The master was not seen at the first pilot, or nobody named the route.
    let known = routed(LOGIC_AU, KNOWN, KNOWN);
    assert_eq!(asked(known, 0, 1, &[UNSEEN]), (vec![1, 3], true));
    // A master Hypha that turns up during the run changes the route: it stops.
    assert_eq!(asked(known, 0, 1, &[UNSEEN, QUIET]), (vec![1], false));
    let unnamed = routed(LOGIC_AU, (0, 0), (0, 0));
    assert_eq!(asked(unnamed, 0, 1, &[UNSEEN]), (vec![1, 3], true));
    // PRE and POST that disagree about the route never start a second pilot.
    let torn = routed(LOGIC_AU, KNOWN, (1, 78));
    assert_eq!(asked(torn, 0, 1, &[QUIET]), (vec![1], false));
}

#[test]
fn an_unread_route_asks_twice_even_for_a_quiet_plan() {
    for (limit, asks) in [
        (-6_000, &[1, 3][..]),
        (-4_000, &[1, 3]),
        (-3_900, &[1, 3]),
        (-1_800, &[1, 3]),
    ] {
        let at = spec(LOGIC_AU);
        let found = asked(at, limit, 0, &[UNSEEN]);
        assert_eq!(found, (asks.to_vec(), true), "ceiling {limit}");
    }
}

/// REAPER: a hardware send, a send past POST or anything unread leaves the master silent
/// while headphones may not be. A silent master then says nothing about them: ask twice.
#[test]
fn a_track_not_read_as_the_one_way_out_asks_twice_even_under_a_silent_master() {
    for automatic in [0, 1] {
        let limit = if automatic == 1 { 0 } else { -1_800 };
        for wired in [0, 2, 255] {
            let mut at = routed(LOGIC_AU, KNOWN, KNOWN);
            at.pair.post.wired = wired;
            let found = asked(at, limit, automatic, &[QUIET]);
            assert_eq!(
                found,
                (vec![1, 3], true),
                "wired {wired} automatic {automatic}"
            );
        }
        // PRE's own byte proves nothing: only POST reads which PRE sits on its track.
        let mut at = routed(LOGIC_AU, KNOWN, KNOWN);
        (at.pair.pre.wired, at.pair.post.wired) = (1, 0);
        assert_eq!(asked(at, limit, automatic, &[QUIET]), (vec![1, 3], true));
    }
}

/// A repeat may skip the second press only while the same answer still holds.
#[test]
fn a_repeat_is_refused_once_the_track_is_no_longer_the_one_way_out() {
    for (wired, allowed) in [(1, true), (0, false)] {
        let mut at = routed(LOGIC_AU, KNOWN, KNOWN);
        at.pair.post.wired = wired;
        // AUTO's request is only its list choice: all zero is the quick list, not a resume.
        let request: program::Descriptor = unsafe { std::mem::zeroed() };
        let mut why = 0;
        let made = unsafe {
            kirin_hypha_product_prepare_diagnostic_v1(
                &at,
                size_of::<Prepared>() as u32,
                0,
                1,
                &request,
                size_of::<program::Descriptor>() as u32,
                1,
                &mut why,
            )
        };
        assert_eq!(!made.is_null(), allowed, "wired {wired}: {why}");
        if !made.is_null() {
            drop(unsafe { Box::from_raw(made) });
        }
    }
}

fn second_pilot(daw: &mut Daw) -> (Box<KirinSignalTrialOwner>, Prepared) {
    let at = spec(LOGIC_AU);
    let mut why = 0;
    let mut first = prepare(&at, 0, 1, None, None, &mut why).unwrap();
    daw.take(&mut first, &at, Some(1));
    let next = successor(&at);
    let second = next_stage(&mut first, &next, UNSEEN).unwrap();
    assert_eq!(second.product.as_ref().unwrap().continuation(), 1);
    daw.emitted_peak = 0.;
    daw.captured = 0;
    (second, next)
}

#[test]
fn each_quiet_pilot_requires_its_own_leak_check() {
    for seen in [
        &[WitnessObservation::Heard][..],
        &[UNSEEN, WitnessObservation::Heard],
    ] {
        assert_eq!(asked(spec(LOGIC_AU), 0, 1, seen), (vec![1], false));
    }
}

#[test]
fn a_changed_endpoint_cannot_carry_the_quiet_return() {
    let mut daw = Daw::new();
    let (mut owner, at) = second_pilot(&mut daw);
    daw.take(&mut owner, &at, None);
    for fault in 0..5 {
        let mut changed = successor(&at);
        match fault {
            0 => changed.pair.post.wired = 1,
            1 => changed.pair.pre.host.prepare += 1,
            2 => changed.pair.post.host.rate += 1,
            3 => changed.pair.generation += 1,
            _ => changed.pair.post.topology += 1,
        }
        assert!(next_stage(&mut owner, &changed, UNSEEN).is_none());
    }
    let offer = next_stage(&mut owner, &successor(&at), UNSEEN).unwrap();
    assert_eq!(offer.product.as_ref().unwrap().continuation(), 0);
}

#[test]
fn losing_the_only_output_blocks_each_successor_even_with_a_quiet_master() {
    for automatic in [0, 1] {
        let mut daw = Daw::new();
        let mut at = routed(LOGIC_AU, KNOWN, KNOWN);
        let limit = if automatic == 1 { 0 } else { -1_800 };
        let plan = (automatic == 0).then(|| signal(&at, limit));
        let mut why = 0;
        let mut owner = prepare(&at, limit, automatic, None, plan, &mut why).unwrap();
        let pilots = if automatic == 1 { 7 } else { 4 };
        for pilot in 1..=pilots {
            let product = owner.product.as_ref().unwrap();
            assert!(matches!(product.phase.schedule, Schedule::Safety(_)));
            assert_eq!(product.binding.trial().ordinal, pilot);
            daw.take(&mut owner, &at, (pilot == 1).then_some(1));

            // Keep the route revision and the master's answer identical.
            // Losing POST's single-output reading alone must fail the comparison.
            let next = successor(&at);
            let mut changed = next;
            changed.pair.post.wired = 0;
            assert!(next_stage(&mut owner, &changed, QUIET).is_none());

            // Control case: the same returned pilot with its original endpoint.
            owner = next_stage(&mut owner, &next, QUIET).unwrap();
            assert_eq!(owner.product.as_ref().unwrap().continuation(), 1);
            at = next;
        }
        assert!(matches!(
            owner.product.as_ref().unwrap().phase.schedule,
            Schedule::Body(_)
        ));
    }
}

#[test]
fn stop_or_playback_during_the_carried_pilot_cuts_the_next_block() {
    use super::super::super::super::native::kirin_hypha_signal_trial_user_stop;
    for fault in 0..4 {
        let mut daw = Daw::new();
        let (mut owner, at) = second_pilot(&mut daw);
        for _ in 0..blocks(3_000) {
            daw.block(&mut *owner, &at);
            if daw.last.0 > 0 {
                break;
            }
        }
        assert!(daw.last.0 > 0);
        match fault {
            0 => unsafe { kirin_hypha_signal_trial_user_stop(&mut *owner) },
            1 => daw.speaker.playing = true,
            2 => daw.prepare += 1,
            _ => daw.bypassed = true,
        }
        for _ in 0..4 {
            daw.block(&mut *owner, &at);
            assert_eq!(daw.last.0, 0);
            daw.speaker.playing = false;
            daw.bypassed = false;
        }
        assert!(next_stage(&mut owner, &successor(&at), UNSEEN).is_none());
    }
}

#[test]
fn expired_press_cannot_arm_the_first_body_block() {
    let mut daw = Daw::new();
    let (mut owner, at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    let phase = &mut owner.product.as_mut().unwrap().phase;
    assert!(phase.carry_until.is_some());
    phase.carry_until = Some(Instant::now());
    daw.emitted_peak = 0.;
    daw.captured = 0;
    for _ in 0..200 {
        daw.block(&mut *owner, &at);
    }
    assert_eq!(daw.emitted_peak, 0.);
    assert!(owner.control.stopped);
}

//! Which pilots and which body one explicit press reaches.
use super::*;

const LEVELS: [i16; 7] = [-6000, -4000, -2000, -1400, -800, -200, 0];

/// Runs the pilots. `asks` names the ordinals an explicit press starts; every
/// other pilot must be bound to the press before it.
fn climb(
    route: Route,
    limit: i16,
    carry: Carry,
    asks: &[u8],
    tag: WitnessObservation,
) -> (ProbeStages, Trial, u64) {
    let mut s = ProbeStages::prepare(route, limit).unwrap();
    let mut prior: Option<Trial> = None;
    let mut command: u64 = 10;
    loop {
        let t = ready(&s);
        assert_eq!(t.peak_cdbfs, LEVELS[usize::from(t.ordinal) - 1].min(limit));
        if asks.contains(&t.ordinal) {
            // An old press never starts the next pilot by itself.
            assert!(prior.is_none() || !s.begin_prepared_command(command, t));
            command += 1;
        } else {
            let last = prior.unwrap();
            let other = Trial {
                peak_cdbfs: -9999,
                ..last
            };
            assert!(!s.bind_adjacent_step(other, command, carry));
            assert!(!s.bind_adjacent_step(last, command + 1, carry));
            assert!(s.bind_adjacent_step(last, command, carry));
            assert!(!s.bind_adjacent_step(last, command, carry));
        }
        assert!(s.begin_prepared_command(command, t));
        let observed = VerdictEvidence {
            heard_by_other_instance: tag.measured_leak(),
            ..proof(t)
        };
        assert!(!s.conclude_product_write(observed, true, tag, command - 1));
        assert!(!s.conclude_product_write(observed, false, tag, command));
        assert!(!s.conclude_product_write(observed, true, WitnessObservation::Heard, command));
        assert!(s.conclude_product_write(observed, true, tag, command));
        assert!(!s.conclude_product_write(observed, true, tag, command));
        prior = Some(t);
        if s.state() == StageState::Complete {
            assert_eq!(s.completed_trial(), prior);
            return (s, t, command);
        }
    }
}

const OPEN: [WitnessObservation; 3] = [
    WitnessObservation::Unobserved,
    WitnessObservation::Quiet,
    WitnessObservation::Unsynchronised,
];

#[test]
fn first_time_route_takes_two_presses_and_the_second_reaches_the_body() {
    for tag in OPEN {
        let (mut s, t, seq) = climb(ROUTE, 0, Carry::TwoPresses, &[1, 3], tag);
        assert_eq!((t.ordinal, t.peak_cdbfs, seq), (7, 0, 12));
        assert_eq!(
            s.take_body_action(t, seq, RouteReview::VerifiedRepeat),
            None
        );
        for bad in [0, seq - 1, seq + 1, u64::MAX] {
            assert_eq!(s.take_body_action(t, bad, RouteReview::RequirePress), None);
        }
        let body = s.take_body_action(t, seq, RouteReview::RequirePress);
        assert_eq!(body.unwrap().get(), seq);
        assert_eq!(s.take_body_action(t, seq, RouteReview::RequirePress), None);
    }
}

#[test]
fn nothing_louder_than_the_look_starts_without_its_own_press() {
    let quiet = WitnessObservation::Unobserved;
    let mut s = ProbeStages::prepare(ROUTE, 0).unwrap();
    let first = ready(&s);
    assert!(s.press(5, first) && s.conclude_product_write(open_proof(first), true, quiet, 5));
    assert!(s.bind_adjacent_step(first, 5, Carry::TwoPresses));
    let second = ready(&s);
    assert_eq!(second.peak_cdbfs, -4000);
    assert!(s.begin_prepared_command(5, second));
    assert!(s.conclude_product_write(open_proof(second), true, quiet, 5));
    // -20 dBFS is ready, but the press that made the two quiet sounds is spent.
    let loud = ready(&s);
    assert_eq!(loud.peak_cdbfs, -2000);
    assert!(!s.bind_adjacent_step(second, 5, Carry::TwoPresses));
    assert!(!s.begin_prepared_command(5, loud));
    assert!(!s.press(5, loud));
    assert!(s.press(6, loud));
}

#[test]
fn a_history_with_more_or_other_presses_never_reaches_the_body() {
    for asks in [&[1, 2, 3, 4, 5, 6, 7][..], &[1, 2, 3], &[1, 3, 7], &[1, 4]] {
        let mut s = ProbeStages::prepare(ROUTE, 0).unwrap();
        let (mut prior, mut seq) = (None::<Trial>, 0);
        while let StageState::AwaitingPress(t) = s.state() {
            if asks.contains(&t.ordinal) {
                seq += 1;
            } else if !s.bind_adjacent_step(prior.unwrap(), seq, Carry::TwoPresses) {
                break;
            }
            assert!(s.begin_prepared_command(seq, t));
            assert!(s.conclude_product_write(proof(t), true, WitnessObservation::Quiet, seq));
            prior = Some(t);
        }
        for review in [RouteReview::RequirePress, RouteReview::VerifiedRepeat] {
            let body = s.take_body_action(prior.unwrap(), seq, review);
            assert!(body.is_none(), "{asks:?}");
        }
    }
}

#[test]
fn body_action_requires_the_same_preparation_route_and_valid_witness() {
    let quiet = WitnessObservation::Unobserved;
    let (mut s, t, seq) = climb(ROUTE, 0, Carry::TwoPresses, &[1, 3], quiet);
    for bad in [
        Trial {
            preparation: t.preparation + 1,
            ..t
        },
        Trial {
            route: Route { plan: 99, ..ROUTE },
            ..t
        },
        Trial {
            route: Route {
                prepare_epoch: 99,
                ..ROUTE
            },
            ..t
        },
        Trial {
            route: Route {
                exact_pair: 99,
                ..ROUTE
            },
            ..t
        },
    ] {
        assert_eq!(
            s.take_body_action(bad, seq, RouteReview::RequirePress),
            None
        );
    }
    for observation in [WitnessObservation::Heard, WitnessObservation::Invalid] {
        let review = observation.review((1, 5), (1, 5), false);
        assert_eq!(s.take_body_action(t, seq, review), None);
    }
    let body = s.take_body_action(t, seq, RouteReview::RequirePress);
    assert_eq!(body.unwrap().get(), seq);
}

#[test]
fn one_press_needs_every_adjacent_level_and_cannot_cross_an_unknown_epoch() {
    for tag in OPEN {
        let (mut s, t, seq) = climb(ROUTE, 0, Carry::Whole, &[1], tag);
        assert_eq!(seq, 11);
        for epoch in [(0, 0), (1, 0)] {
            assert_eq!(
                s.take_body_action(t, seq, tag.review(epoch, epoch, true)),
                None
            );
        }
        let review = tag.review((1, 5), (1, 5), true);
        assert_eq!(s.take_body_action(t, seq + 1, review), None);
        assert_eq!(s.take_body_action(t, seq, review).unwrap().get(), seq);
        assert_eq!(s.take_body_action(t, seq, review), None);
    }
}

#[test]
fn a_lower_ceiling_is_kept_and_its_body_is_never_louder_than_its_last_pilot() {
    // A low ceiling is not evidence of a single output.
    for (limit, last, asks) in [
        (-12_000, 4, &[1, 3][..]),
        (-6_000, 4, &[1, 3]),
        (-5_000, 4, &[1, 3]),
        (-4_000, 4, &[1, 3]),
        (-3_999, 4, &[1, 3]),
        (-3_000, 4, &[1, 3]),
        (-1_800, 4, &[1, 3]),
        (-1_000, 5, &[1, 3]),
    ] {
        let quiet = WitnessObservation::Quiet;
        let (mut s, t, seq) = climb(ROUTE, limit, Carry::TwoPresses, asks, quiet);
        assert_eq!((t.ordinal, t.peak_cdbfs), (last, limit));
        let next = s.take_body_action(t, seq + 1, RouteReview::RequirePress);
        assert_eq!(next, None);
        assert!(s
            .take_body_action(t, seq, RouteReview::RequirePress)
            .is_some());
    }
}

#[test]
fn a_quiet_ceiling_cannot_replace_a_route_proof() {
    for limit in [-12_000, -6_000, -4_000, -3_999, -1_800, 0] {
        assert!(!Carry::TwoPresses.reaches_past(LOOK_AFTER, limit));
        let (mut s, t, seq) = climb(ROUTE, limit, Carry::Whole, &[1], WitnessObservation::Quiet);
        assert_eq!(s.take_body_action(t, seq, RouteReview::RequirePress), None);
        assert!(s
            .take_body_action(t, seq, RouteReview::VerifiedRepeat)
            .is_some());
    }
}

use super::*;

const ROUTE: Route = Route {
    plan: 1,
    prepare_epoch: 2,
    exact_pair: 3,
};

fn ready(stage: &ProbeStages) -> Trial {
    let StageState::AwaitingPress(trial) = stage.state() else {
        panic!("no next stage")
    };
    trial
}

fn proof(trial: Trial) -> VerdictEvidence {
    VerdictEvidence {
        trial,
        reached_exact_post: Some(true),
        heard_by_other_instance: Some(false),
        peak_gain_db: Some(0.0),
    }
}

#[test]
fn an_exact_new_press_is_required_for_each_stage() {
    let mut stage = ProbeStages::prepare(ROUTE, 0).unwrap();
    let mut levels = Vec::new();
    let mut press = 1;
    while stage.state() != StageState::Complete {
        let t = ready(&stage);
        levels.push(t.peak_cdbfs);
        assert!(!stage.conclude(proof(t)));
        assert!(!stage.press(
            press,
            Trial {
                ordinal: t.ordinal + 1,
                ..t
            }
        ));
        press += 1;
        assert!(stage.press(press, t));
        assert!(!stage.conclude(proof(Trial {
            route: Route {
                prepare_epoch: 6,
                ..ROUTE
            },
            ..t
        })));
        assert!(stage.conclude(proof(t)));
        assert!(!stage.press(press, t));
        press += 1;
    }
    assert_eq!(levels, [-6000, -4000, -2000, -1400, -800, -200, 0]);
}

#[test]
fn each_failure_latches_without_progression() {
    for (want, reached, leak, gain) in [
        (Trip::NoPath, false, false, Some(0.0)),
        (Trip::Leak, true, true, Some(0.0)),
        (Trip::GainTooHigh, true, false, Some(20.0)),
    ] {
        let mut stage = ProbeStages::prepare(ROUTE, -1800).unwrap();
        let t = ready(&stage);
        assert!(stage.press(1, t));
        assert!(stage.conclude(VerdictEvidence {
            trial: t,
            reached_exact_post: Some(reached),
            heard_by_other_instance: Some(leak),
            peak_gain_db: gain
        }));
        assert_eq!(stage.state(), StageState::Stopped(want));
        assert!(!stage.press(2, t));
    }
}

#[test]
fn low_requested_ceiling_is_never_exceeded_and_unknown_gain_cannot_advance() {
    let mut stage = ProbeStages::prepare(ROUTE, -6500).unwrap();
    let first = ready(&stage);
    assert_eq!(first.peak_cdbfs, -6500);
    assert!(stage.press(1, first));
    assert!(stage.conclude(VerdictEvidence {
        peak_gain_db: None,
        ..proof(first)
    }));
    let lower = ready(&stage);
    assert_eq!(lower.peak_cdbfs, -6500);
    assert!(stage.press(2, lower));
    assert!(stage.conclude(VerdictEvidence {
        peak_gain_db: None,
        ..proof(lower)
    }));
    assert_eq!(stage.state(), StageState::Stopped(Trip::StateUnknown));
}

#[test]
fn missing_pilot_observation_cannot_be_mistaken_for_no_leak_or_no_path() {
    for (reached, heard, expected) in [
        (Some(true), None, Trip::StateUnknown),
        (None, Some(false), Trip::StateUnknown),
        (None, Some(true), Trip::Leak),
        (Some(false), None, Trip::NoPath),
    ] {
        let mut stage = ProbeStages::prepare(ROUTE, 0).unwrap();
        let trial = ready(&stage);
        assert!(stage.press(1, trial));
        assert!(stage.conclude(VerdictEvidence {
            reached_exact_post: reached,
            heard_by_other_instance: heard,
            ..proof(trial)
        }));
        assert_eq!(stage.state(), StageState::Stopped(expected));
        assert!(!stage.press(2, trial));
    }
}

#[test]
fn interrupted_trial_rejects_late_completion_and_stale_writer_cannot_stop_next_trial() {
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let first = ready(&stages);
    assert!(stages.press(1, first));
    assert!(stages.conclude(proof(first)));
    let second = ready(&stages);
    assert!(stages.press(2, second));
    assert!(!stages.interrupt(first));
    assert_eq!(stages.state(), StageState::Checking(second));
    assert!(stages.interrupt(second));
    assert!(!stages.conclude(proof(second)));
    assert!(!stages.press(3, second));
    assert_eq!(stages.state(), StageState::Stopped(Trip::Interrupted));
}

#[test]
fn blocked_audio_reason_stays_latched_and_does_not_replace_a_manual_stop() {
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let trial = ready(&stages);
    assert!(stages.press(1, trial));
    assert!(stages.withhold_trial(trial, Withhold::DawPlaying));
    assert_eq!(
        stages.state(),
        StageState::Stopped(Trip::Withheld(Withhold::DawPlaying))
    );
    assert!(!stages.withhold_trial(trial, Withhold::RouteChanged));
    assert!(!stages.interrupt(trial));
    assert!(!stages.conclude(proof(trial)));
    assert!(!stages.press(2, trial));
    assert_eq!(
        stages.state(),
        StageState::Stopped(Trip::Withheld(Withhold::DawPlaying))
    );

    let mut new = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let manual = ready(&new);
    assert!(new.press(1, manual));
    assert!(new.interrupt(manual));
    assert!(!new.withhold_trial(manual, Withhold::DawPlaying));
    assert_eq!(new.state(), StageState::Stopped(Trip::Interrupted));
}

#[test]
fn monitor_wire_has_five_states_and_never_invents_a_quiet_observation() {
    use WitnessObservation::{Heard, Invalid, Quiet, Unobserved};
    for tag in 0..=u8::MAX {
        let observation = WitnessObservation::from_wire(tag);
        let expected = match tag {
            0 => (Unobserved, None),
            1 => (Quiet, Some(false)),
            2 => (Heard, Some(true)),
            4 => (WitnessObservation::Unsynchronised, None),
            _ => (Invalid, None),
        };
        assert_eq!((observation, observation.measured_leak()), expected);
    }
}

#[test]
fn only_the_same_known_pair_can_reuse_a_verified_route() {
    use RouteReview::{RequirePress, Stop, VerifiedRepeat};
    use WitnessObservation::{Heard, Invalid, Quiet, Unobserved};
    let route = (1, 19);
    for repeated in [false, true] {
        for observation in [Quiet, Unobserved, WitnessObservation::Unsynchronised] {
            let want = if repeated {
                VerifiedRepeat
            } else {
                RequirePress
            };
            assert_eq!(observation.review(route, route, repeated), want);
            for wrong in [(1, 18), (1, 0), (0, 0), (2, 19)] {
                assert_eq!(
                    observation.review(route, wrong, repeated),
                    Stop(Trip::StateUnknown)
                );
                assert_eq!(
                    observation.review(wrong, route, repeated),
                    Stop(Trip::StateUnknown)
                );
            }
            for wrong in [(0, 19), (2, 19), (3, 19)] {
                assert_eq!(
                    observation.review(wrong, wrong, repeated),
                    Stop(Trip::StateUnknown)
                );
            }
        }
        for unknown in [(0, 0), (1, 0)] {
            assert_eq!(Unobserved.review(unknown, unknown, repeated), RequirePress);
            assert_eq!(
                WitnessObservation::Unsynchronised.review(unknown, unknown, repeated),
                RequirePress
            );
            assert_eq!(
                Quiet.review(unknown, unknown, repeated),
                Stop(Trip::StateUnknown)
            );
        }
        assert_eq!(Heard.review(route, route, repeated), Stop(Trip::Leak));
        assert_eq!(
            Invalid.review(route, route, repeated),
            Stop(Trip::StateUnknown)
        );
    }
}

#[test]
fn wire_failures_do_not_advance_an_observed_trial_or_reuse_a_press() {
    use WitnessObservation::{Heard, Invalid, Unobserved};
    for (observation, expected) in [
        (Unobserved, Trip::StateUnknown),
        (WitnessObservation::Unsynchronised, Trip::StateUnknown),
        (Heard, Trip::Leak),
        (Invalid, Trip::StateUnknown),
    ] {
        let mut stages = ProbeStages::prepare(ROUTE, 0).unwrap();
        let trial = ready(&stages);
        assert!(stages.press(7, trial));
        assert!(stages.conclude(VerdictEvidence {
            heard_by_other_instance: observation.measured_leak(),
            ..proof(trial)
        }));
        assert_eq!(stages.state(), StageState::Stopped(expected));
        assert!(!stages.press(8, trial));
        assert!(!stages.conclude(proof(trial)));
        assert_eq!(stages.completed_trial(), None);
    }
}

fn product_ladder(
    route: Route,
    repeat: bool,
    tag: WitnessObservation,
) -> (ProbeStages, Trial, u64) {
    let mut s = ProbeStages::prepare(route, 0).unwrap();
    let mut prior: Option<Trial> = None;
    let mut command: u64 = 11;
    for (index, level) in [-6000, -4000, -2000, -1400, -800, -200, 0]
        .into_iter()
        .enumerate()
    {
        let t = ready(&s);
        assert_eq!((t.ordinal, t.peak_cdbfs), (index as u8 + 1, level));
        if let Some(last) = prior {
            if repeat {
                assert!(!s.bind_adjacent_step(
                    Trial {
                        peak_cdbfs: -9999,
                        ..last
                    },
                    command
                ));
                assert!(s.bind_adjacent_step(last, command));
                assert!(!s.bind_adjacent_step(last, command));
            } else {
                assert!(!s.begin_prepared_command(command, t));
                command += 1;
            }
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
    }
    assert_eq!(s.completed_trial(), prior);
    (s, prior.unwrap(), command)
}

#[test]
fn first_product_run_requires_seven_exact_presses_and_a_different_body_press() {
    for tag in [
        WitnessObservation::Unobserved,
        WitnessObservation::Quiet,
        WitnessObservation::Unsynchronised,
    ] {
        let (mut s, t, seq) = product_ladder(ROUTE, false, tag);
        let review = tag.review((1, 9), (1, 9), false);
        assert_eq!(seq, 17);
        assert_eq!(
            s.take_body_action(t, seq, RouteReview::VerifiedRepeat, None),
            None
        );
        for bad in [None, Some(0), Some(seq), Some(seq - 1), Some(u64::MAX)] {
            assert_eq!(s.take_body_action(t, seq, review, bad), None);
        }
        assert_eq!(s.take_body_action(t, seq - 1, review, Some(seq + 1)), None);
        assert_eq!(
            s.take_body_action(t, seq, review, Some(seq + 1))
                .unwrap()
                .get(),
            seq + 1
        );
        assert_eq!(s.take_body_action(t, seq, review, Some(seq + 2)), None);
    }
}

#[test]
fn body_action_requires_the_same_preparation_route_and_valid_witness() {
    let (mut s, t, seq) = product_ladder(ROUTE, false, WitnessObservation::Unobserved);
    let action = Some(seq + 1);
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
            s.take_body_action(bad, seq, RouteReview::RequirePress, action),
            None
        );
    }
    for observation in [WitnessObservation::Heard, WitnessObservation::Invalid] {
        assert_eq!(
            s.take_body_action(t, seq, observation.review((1, 5), (1, 5), false), action),
            None
        );
    }
    assert_eq!(
        s.take_body_action(t, seq, RouteReview::RequirePress, action)
            .unwrap()
            .get(),
        seq + 1
    );
}

#[test]
fn verified_repeat_needs_every_adjacent_level_and_cannot_cross_an_unknown_epoch() {
    for tag in [
        WitnessObservation::Unobserved,
        WitnessObservation::Quiet,
        WitnessObservation::Unsynchronised,
    ] {
        let (mut s, t, seq) = product_ladder(ROUTE, true, tag);
        assert_eq!(seq, 11);
        for epoch in [(0, 0), (1, 0)] {
            let review = tag.review(epoch, epoch, true);
            assert_eq!(s.take_body_action(t, seq, review, None), None);
            assert_eq!(s.take_body_action(t, seq, review, Some(seq + 1)), None);
        }
        let review = tag.review((1, 5), (1, 5), true);
        assert_eq!(s.take_body_action(t, seq, review, Some(seq + 1)), None);
        assert_eq!(s.take_body_action(t, seq, review, None).unwrap().get(), seq);
        assert_eq!(s.take_body_action(t, seq, review, None), None);
    }
}

#[test]
fn lost_observer_bad_gain_or_missing_post_never_become_manual_approval() {
    use WitnessObservation::{Heard, Invalid, Unobserved};
    for (tag, post, gain, reason) in [
        (Invalid, Some(true), 0.0, Trip::StateUnknown),
        (Heard, Some(true), 0.0, Trip::Leak),
        (Unobserved, Some(false), 0.0, Trip::NoPath),
        (Unobserved, None, 0.0, Trip::StateUnknown),
        (Unobserved, Some(true), 20.0, Trip::GainTooHigh),
        (Unobserved, Some(true), f32::NAN, Trip::StateUnknown),
    ] {
        let mut s = ProbeStages::prepare(ROUTE, 0).unwrap();
        let t = ready(&s);
        assert!(!s.press(u64::MAX, t));
        assert!(s.press(1, t));
        let e = VerdictEvidence {
            trial: t,
            reached_exact_post: post,
            heard_by_other_instance: tag.measured_leak(),
            peak_gain_db: Some(gain),
        };
        assert!(s.conclude_product_write(e, true, tag, 1));
        assert_eq!(s.state(), StageState::Stopped(reason));
        assert_eq!(
            s.take_body_action(t, 1, RouteReview::RequirePress, Some(2)),
            None
        );
        assert!(!s.press(2, t));
    }
}

#[test]
fn product_cannot_drop_or_replace_a_witness_during_the_ladder() {
    use WitnessObservation::{Heard, Quiet, Unobserved, Unsynchronised};
    for (old, new, reason) in [
        (Unobserved, Unsynchronised, Trip::StateUnknown),
        (Unsynchronised, Unobserved, Trip::StateUnknown),
        (Quiet, Unsynchronised, Trip::StateUnknown),
        (Unsynchronised, Quiet, Trip::StateUnknown),
        (Unsynchronised, Heard, Trip::Leak),
        (Quiet, Unobserved, Trip::StateUnknown),
        (Unobserved, Quiet, Trip::StateUnknown),
        (Quiet, Heard, Trip::Leak),
        (Unobserved, Heard, Trip::Leak),
    ] {
        let mut s = ProbeStages::prepare(ROUTE, 0).unwrap();
        for (seq, tag) in [(1, old), (2, new)] {
            let t = ready(&s);
            let e = VerdictEvidence {
                heard_by_other_instance: tag.measured_leak(),
                ..proof(t)
            };
            assert!(s.press(seq, t));
            assert!(s.conclude_product_write(e, true, tag, seq));
            assert_eq!(
                s.take_body_action(t, seq, RouteReview::RequirePress, Some(seq + 1)),
                None
            );
        }
        assert_eq!(s.state(), StageState::Stopped(reason));
    }
}

#[test]
fn product_preserves_a_lower_ceiling_and_rejects_mixed_or_stale_actions() {
    for automatic in [false, true] {
        let mut s = ProbeStages::prepare(ROUTE, -1800).unwrap();
        let mut prior = None;
        for (seq, level) in [(1, -6000), (2, -4000), (3, -2000), (4, -1800)] {
            let t = ready(&s);
            assert_eq!(t.peak_cdbfs, level);
            if seq == 2 && automatic {
                assert!(s.bind_adjacent_step(prior.unwrap(), 1));
            }
            let command = if seq == 2 && automatic { 1 } else { seq };
            assert!(s.begin_prepared_command(command, t));
            assert!(s.conclude_product_write(proof(t), true, WitnessObservation::Quiet, command));
            prior = Some(t);
        }
        let t = prior.unwrap();
        assert_eq!(
            s.take_body_action(t, 4, RouteReview::VerifiedRepeat, None),
            None
        );
        assert_eq!(
            s.take_body_action(t, 4, RouteReview::RequirePress, Some(5))
                .is_some(),
            !automatic
        );
    }
}

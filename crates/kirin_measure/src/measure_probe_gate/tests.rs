use super::*;

const ROUTE: Route = Route {
    plan: 2,
    prepare_epoch: 3,
    exact_pair: 4,
};

fn stopped() -> BlockEvidence {
    BlockEvidence {
        host: HostFormat {
            host_id: 1,
            host_version: 2,
            wrapper: Wrapper::Vst3,
        },
        sample_rate: 48_000,
        frames: 960,
        transport: Transport::Stopped,
        recording: Some(false),
        offline: Some(false),
        bypass: Some(false),
        position: Some(1_000),
        callback_ns: Some(1),
        input_peak: Some(0.0),
        route: Some(ROUTE),
        post_muted: Some(PostMuteProof::from_cleared_output(ROUTE, 1, 48_000)),
    }
}

fn tick(gate: &mut ProbeGate, mut facts: BlockEvidence) -> Decision {
    if facts.callback_ns.is_some() {
        let now = gate
            .previous_ns
            .unwrap_or(1)
            .max(gate.last_used_post_mute_ns)
            + 20_000_000;
        facts.callback_ns = Some(now);
        if let Some(proof) = &mut facts.post_muted {
            proof.callback_ns = now - 1;
        }
    }
    gate.block_with_proof(facts, true)
}

fn warmed() -> ProbeGate {
    let mut gate = ProbeGate::default();
    for _ in 0..=26 {
        assert_ne!(tick(&mut gate, stopped()), Decision::MayEmit);
    }
    assert!(gate.press(1, ROUTE));
    assert_eq!(tick(&mut gate, stopped()), Decision::MayEmit);
    gate
}

#[test]
fn any_missing_condition_stops_and_never_rearms_without_a_new_press() {
    let good = stopped();
    let cases = [
        (
            BlockEvidence {
                transport: Transport::Playing,
                ..good
            },
            Withhold::DawPlaying,
        ),
        (
            BlockEvidence {
                transport: Transport::Unknown,
                ..good
            },
            Withhold::StateUnknown,
        ),
        (
            BlockEvidence {
                recording: Some(true),
                ..good
            },
            Withhold::Recording,
        ),
        (
            BlockEvidence {
                recording: None,
                ..good
            },
            Withhold::StateUnknown,
        ),
        (
            BlockEvidence {
                offline: Some(true),
                ..good
            },
            Withhold::Rendering,
        ),
        (
            BlockEvidence {
                offline: None,
                ..good
            },
            Withhold::StateUnknown,
        ),
        (
            BlockEvidence {
                bypass: Some(true),
                ..good
            },
            Withhold::Bypassed,
        ),
        (
            BlockEvidence {
                position: None,
                ..good
            },
            Withhold::StateUnknown,
        ),
        (
            BlockEvidence {
                callback_ns: None,
                ..good
            },
            Withhold::StateUnknown,
        ),
        (
            BlockEvidence {
                position: Some(1_001),
                ..good
            },
            Withhold::RouteChanged,
        ),
        (
            BlockEvidence {
                input_peak: Some(SILENCE_PEAK),
                ..good
            },
            Withhold::InputActive,
        ),
        (
            BlockEvidence {
                input_peak: Some(f32::NAN),
                ..good
            },
            Withhold::StateUnknown,
        ),
        (
            BlockEvidence {
                post_muted: None,
                ..good
            },
            Withhold::NoPair,
        ),
        (
            BlockEvidence {
                route: Some(Route {
                    prepare_epoch: 5,
                    ..ROUTE
                }),
                ..good
            },
            Withhold::RouteChanged,
        ),
        (
            BlockEvidence {
                post_muted: Some(PostMuteProof::from_cleared_output(
                    Route { plan: 8, ..ROUTE },
                    1,
                    48_000,
                )),
                ..good
            },
            Withhold::NoPair,
        ),
    ];
    for (bad, reason) in cases {
        let mut gate = warmed();
        assert_eq!(tick(&mut gate, bad), Decision::PassThrough(reason));
        assert_eq!(gate.last_stop(), Some(reason));
        for _ in 0..=26 {
            assert_ne!(tick(&mut gate, good), Decision::MayEmit);
        }
        assert!(!gate.press(1, ROUTE));
        assert!(gate.press(2, ROUTE));
        assert_eq!(tick(&mut gate, good), Decision::MayEmit);
    }
}

#[test]
fn shipping_list_is_empty_even_with_positive_transport_and_post_evidence() {
    assert!(PROVEN_FORMATS.is_empty());
    let mut gate = warmed();
    assert_eq!(
        gate.block(stopped()),
        Decision::PassThrough(Withhold::StateUnknown)
    );
    assert_eq!(gate.last_stop(), Some(Withhold::StateUnknown));
}

#[test]
fn early_press_cannot_wait_and_emit_later() {
    let mut gate = ProbeGate::default();
    assert!(gate.press(1, ROUTE));
    assert_ne!(tick(&mut gate, stopped()), Decision::MayEmit);
    for _ in 0..=28 {
        assert_ne!(tick(&mut gate, stopped()), Decision::MayEmit);
    }
    assert!(!gate.press(1, ROUTE));
    assert!(gate.press(2, ROUTE));
    assert_eq!(tick(&mut gate, stopped()), Decision::MayEmit);
    gate.stop();
    assert_eq!(gate.last_stop(), Some(Withhold::UserStopped));
}

#[test]
fn fast_blocks_or_callback_gaps_cannot_forge_half_a_second() {
    let mut gate = ProbeGate::default();
    for stamp in 1..=28 {
        assert_ne!(
            gate.block_with_proof(
                BlockEvidence {
                    callback_ns: Some(stamp),
                    ..stopped()
                },
                true
            ),
            Decision::MayEmit
        );
    }
    assert!(gate.press(1, ROUTE));
    assert_eq!(
        gate.block_with_proof(
            BlockEvidence {
                callback_ns: Some(29),
                ..stopped()
            },
            true
        ),
        Decision::PassThrough(Withhold::DawPlaying)
    );
    let mut ready = warmed();
    assert_eq!(
        ready.block_with_proof(
            BlockEvidence {
                callback_ns: Some(4_000_000_000),
                ..stopped()
            },
            true
        ),
        Decision::PassThrough(Withhold::StateUnknown)
    );
}

#[test]
fn one_post_mute_proof_never_authorizes_two_pre_blocks_or_future_time() {
    for invalid in 0..=3 {
        let mut gate = warmed();
        let last_mute = gate.last_used_post_mute_ns;
        let next = gate.previous_ns.unwrap() + 20_000_000;
        let (time, rate) = match invalid {
            0 => (last_mute, 48_000), // Replay despite still being in the time window.
            1 => (next + 1, 48_000),  // Future proof.
            2 => (last_mute - 1, 48_000), // Older than the one already spent.
            _ => (next - 1, 44_100),  // Different callback family.
        };
        let facts = BlockEvidence {
            callback_ns: Some(next),
            post_muted: Some(PostMuteProof::from_cleared_output(ROUTE, time, rate)),
            ..stopped()
        };
        assert_eq!(
            gate.block_with_proof(facts, true),
            Decision::PassThrough(Withhold::NoPair)
        );
        assert_eq!(gate.last_stop(), Some(Withhold::NoPair));
    }
}

/// A stopped callback of `frames` that PRE sees `late` after the POST mute before it.
fn late_block(gate: &mut ProbeGate, frames: u32, late: u64, fresh: bool) -> Decision {
    let last = gate.previous_ns.unwrap_or(1);
    let muted = if fresh {
        last + 1
    } else {
        gate.last_used_post_mute_ns
    };
    let facts = BlockEvidence {
        frames,
        callback_ns: Some(last + late),
        post_muted: Some(PostMuteProof::from_cleared_output(ROUTE, muted, 48_000)),
        ..stopped()
    };
    gate.block_with_proof(facts, true)
}

#[test]
fn a_late_callback_keeps_its_own_mute_but_no_mute_covers_two_blocks() {
    for frames in [64_u32, 128, 512, 1_024] {
        let usual = u64::from(frames) * 1_000_000_000 / 48_000;
        let warm = || {
            let mut gate = ProbeGate::default();
            for _ in 0..=24_000 / frames + 40 {
                late_block(&mut gate, frames, usual, true);
            }
            assert!(gate.press(1, ROUTE));
            assert_eq!(
                late_block(&mut gate, frames, usual, true),
                Decision::MayEmit
            );
            gate
        };
        for late in [usual * 2 + 2, 22_000_000, 60_000_000, 99_000_000] {
            let mut gate = warm();
            assert_eq!(
                late_block(&mut gate, frames, late, true),
                Decision::MayEmit,
                "{frames} frames, {late} ns late"
            );
            // The same mute never lets a second block out, however soon it comes.
            assert_eq!(
                late_block(&mut gate, frames, usual, false),
                Decision::PassThrough(Withhold::NoPair)
            );
        }
        let gone = (usual * 4).max(100_000_000) + 1;
        assert_ne!(
            late_block(&mut warm(), frames, gone, true),
            Decision::MayEmit
        );
    }
}

#[test]
fn repeat_review_never_replaces_current_post_mute_or_pair_evidence() {
    use crate::measure_probe_stages::{RouteReview, WitnessObservation};
    for observation in [WitnessObservation::Unobserved, WitnessObservation::Quiet] {
        assert_eq!(
            observation.review((1, 19), (1, 19), true),
            RouteReview::VerifiedRepeat
        );
        let mut gate = warmed();
        let mut facts = stopped();
        facts.post_muted = None;
        assert_eq!(
            tick(&mut gate, facts),
            Decision::PassThrough(Withhold::NoPair)
        );
        assert!(!gate.press(1, ROUTE));
        assert_ne!(tick(&mut gate, stopped()), Decision::MayEmit);

        let mut gate = warmed();
        let mut facts = stopped();
        facts.route = Some(Route {
            exact_pair: 7,
            ..ROUTE
        });
        assert_eq!(
            tick(&mut gate, facts),
            Decision::PassThrough(Withhold::RouteChanged)
        );
        assert_ne!(tick(&mut gate, stopped()), Decision::MayEmit);
    }
}

#[test]
fn product_confirmation_is_not_a_substitute_for_admission_or_live_transport() {
    use crate::measure_probe_stages::{RouteReview, WitnessObservation};
    let review = WitnessObservation::Unobserved.review((0, 0), (0, 0), true);
    assert_eq!(review, RouteReview::RequirePress);
    for facts in [
        BlockEvidence {
            recording: Some(true),
            ..stopped()
        },
        BlockEvidence {
            offline: Some(true),
            ..stopped()
        },
        BlockEvidence {
            position: None,
            ..stopped()
        },
        BlockEvidence {
            position: Some(1001),
            ..stopped()
        },
        BlockEvidence {
            input_peak: Some(1.0),
            ..stopped()
        },
        BlockEvidence {
            post_muted: None,
            ..stopped()
        },
        BlockEvidence {
            transport: Transport::Playing,
            ..stopped()
        },
    ] {
        let mut gate = warmed();
        assert_ne!(tick(&mut gate, facts), Decision::MayEmit);
        for _ in 0..30 {
            assert_ne!(tick(&mut gate, stopped()), Decision::MayEmit);
        }
        assert_ne!(gate.block_with_proof(stopped(), false), Decision::MayEmit);
    }
}

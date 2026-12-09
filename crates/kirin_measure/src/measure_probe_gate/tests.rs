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
        post_muted_route: Some(ROUTE),
    }
}

fn tick(gate: &mut ProbeGate, mut facts: BlockEvidence) -> Decision {
    if facts.callback_ns.is_some() {
        facts.callback_ns = Some(gate.previous_ns.unwrap_or(1) + 20_000_000);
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
                post_muted_route: None,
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
                post_muted_route: Some(Route { plan: 8, ..ROUTE }),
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

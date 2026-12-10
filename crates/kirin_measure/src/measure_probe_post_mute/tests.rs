use super::*;
use crate::measure_probe_gate::{
    BlockEvidence, Decision, HostFormat, ProbeGate, Transport, Wrapper,
};

const ROUTE: Route = Route {
    plan: 10,
    prepare_epoch: 20,
    exact_pair: 30,
};

#[test]
fn ordinary_output_keeps_every_bit_and_no_ready_receipt() {
    let mut mute = PostMute::default();
    let before = [0x8000_0000, 0x7fc0_0001, 0x3e80_0000, 0x0000_0001];
    let mut signal = before.map(f32::from_bits);
    assert_eq!(
        mute.clear_output(&mut [&mut signal], 4, Some(48_000), Some(ROUTE), Some(1)),
        PostOutputReceipt {
            status: PostMuteStatus::PassThrough,
            ready: None
        }
    );
    assert_eq!(signal.map(f32::to_bits), before);
}

#[test]
fn proof_follows_clearing_the_exact_output_not_a_request() {
    let mut mute = PostMute::default();
    assert!(mute.begin_exact(ROUTE, 48_000));
    let mut wrong = [1.0f32; 2];
    assert_eq!(
        mute.clear_output(&mut [&mut wrong], 3, Some(48_000), Some(ROUTE), Some(1))
            .ready,
        None
    );
    assert_eq!(wrong, [0.0, 0.0]);
    let mut left = [1.0f32; 4];
    let mut right = [0.5f32; 4];
    assert_eq!(
        mute.clear_output(
            &mut [&mut left, &mut right],
            4,
            Some(48_000),
            Some(ROUTE),
            Some(1)
        )
        .ready,
        Some(PostMuteProof::from_cleared_output(ROUTE, 1, 48_000))
    );
    assert_eq!(
        mute.clear_output(
            &mut [&mut left, &mut right],
            4,
            Some(48_000),
            Some(ROUTE),
            None
        )
        .ready,
        None
    );
    assert_eq!(left, [0.0; 4]);
    assert_eq!(right, [0.0; 4]);

    // Existing shipping approval list is empty; even a genuine mute proof
    // cannot enable PRE output before independent host/format validation.
    let mut pre = ProbeGate::default();
    assert!(pre.press(1, ROUTE));
    assert_ne!(
        pre.block(BlockEvidence {
            host: HostFormat {
                host_id: 1,
                host_version: 2,
                wrapper: Wrapper::Au
            },
            sample_rate: 48_000,
            frames: 4,
            transport: Transport::Stopped,
            recording: Some(false),
            offline: Some(false),
            bypass: Some(false),
            position: Some(4),
            callback_ns: Some(1),
            input_peak: Some(0.0),
            route: Some(ROUTE),
            post_muted: Some(PostMuteProof::from_cleared_output(ROUTE, 1, 48_000)),
        }),
        Decision::MayEmit
    );
}

#[test]
fn latency_and_quiet_tail_are_both_required_before_releasing() {
    let mut mute = PostMute::default();
    assert!(mute.begin_exact(ROUTE, 8_000));
    assert!(!mute.pre_stopped(
        Route {
            prepare_epoch: 999,
            ..ROUTE
        },
        Some(120)
    ));
    assert!(mute.pre_stopped(ROUTE, Some(120)));
    for _ in 0..2 {
        let mut quiet = [0.0f32; 4_000];
        assert_eq!(
            mute.clear_output(&mut [&mut quiet], 4_000, Some(8_000), Some(ROUTE), Some(1))
                .status,
            PostMuteStatus::Muted
        );
    }
    let mut still_audible = [QUIET_TAIL_PEAK; 200];
    assert_eq!(
        mute.clear_output(
            &mut [&mut still_audible],
            200,
            Some(8_000),
            Some(ROUTE),
            Some(1)
        )
        .status,
        PostMuteStatus::Muted
    );
    assert!(still_audible.iter().all(|&v| v == 0.0));
    let mut quiet = [0.0f32; 200];
    assert_eq!(
        mute.clear_output(&mut [&mut quiet], 200, Some(8_000), Some(ROUTE), Some(1))
            .status,
        PostMuteStatus::Muted
    );
    let mut fresh = [0.25f32; 2];
    assert_eq!(
        mute.clear_output(&mut [&mut fresh], 2, Some(8_000), Some(ROUTE), Some(1))
            .status,
        PostMuteStatus::PassThrough
    );
    assert_eq!(fresh, [0.25; 2]);
}

#[test]
fn tail_limit_keeps_mute_and_unknown_delay_does_not_silently_release() {
    let mut mute = PostMute::default();
    assert!(mute.begin_exact(ROUTE, 8_000));
    assert!(mute.pre_stopped(ROUTE, Some(0)));
    for _ in 0..60 {
        let mut audible = [0.01f32; 4_000];
        assert_eq!(
            mute.clear_output(
                &mut [&mut audible],
                4_000,
                Some(8_000),
                Some(ROUTE),
                Some(1)
            )
            .ready,
            None
        );
        assert!(audible.iter().all(|&v| v == 0.0));
    }
    assert!(!mute.request_quiet_tail_release(ROUTE));
    let mut quiet = [0.0f32; 32];
    assert_eq!(
        mute.clear_output(&mut [&mut quiet], 32, Some(8_000), Some(ROUTE), Some(1))
            .status,
        PostMuteStatus::TailActive
    );
    assert!(mute.request_quiet_tail_release(ROUTE));
    let mut returned_tail = [0.2f32; 32];
    assert_eq!(
        mute.clear_output(
            &mut [&mut returned_tail],
            32,
            Some(8_000),
            Some(ROUTE),
            Some(1)
        )
        .status,
        PostMuteStatus::TailActive
    );
    assert_eq!(returned_tail, [0.0; 32]);
    assert_eq!(
        mute.clear_output(&mut [&mut quiet], 32, Some(8_000), Some(ROUTE), Some(1))
            .status,
        PostMuteStatus::TailActive
    );
    assert!(!mute.begin_exact(ROUTE, 8_000));
    assert!(mute.request_quiet_tail_release(ROUTE));
    assert_eq!(
        mute.clear_output(&mut [&mut quiet], 32, Some(8_000), Some(ROUTE), Some(1))
            .status,
        PostMuteStatus::TailActive
    );
    assert!(mute.begin_exact(ROUTE, 8_000));
    assert!(mute.pre_stopped(ROUTE, None));
    assert!(!mute.request_quiet_tail_release(ROUTE));
    assert_eq!(
        mute.clear_output(&mut [&mut quiet], 32, Some(8_000), Some(ROUTE), Some(1))
            .status,
        PostMuteStatus::TailActive
    );
}

#[test]
fn unverified_post_rate_latches_silence_and_never_reissues_old_route_proof() {
    for unknown_rate in [None, Some(44_100)] {
        let mut mute = PostMute::default();
        assert!(mute.begin_exact(ROUTE, 48_000));
        let mut samples = [0.2; 4];
        assert!(mute
            .clear_output(&mut [&mut samples], 4, Some(48_000), Some(ROUTE), Some(1))
            .ready
            .is_some());
        let mut samples = [0.3; 4];
        assert_eq!(
            mute.clear_output(&mut [&mut samples], 4, unknown_rate, Some(ROUTE), Some(2)),
            PostOutputReceipt {
                status: PostMuteStatus::TailActive,
                ready: None
            }
        );
        assert_eq!(samples, [0.0; 4]);
        assert!(!mute.request_quiet_tail_release(ROUTE));
        assert_eq!(
            mute.clear_output(&mut [&mut samples], 4, Some(48_000), Some(ROUTE), Some(3)),
            PostOutputReceipt {
                status: PostMuteStatus::TailActive,
                ready: None
            }
        );
        assert!(mute.request_quiet_tail_release(ROUTE));
        // A mismatched block must revoke even an already-pending release.
        assert_eq!(
            mute.clear_output(&mut [&mut samples], 4, unknown_rate, Some(ROUTE), Some(4))
                .ready,
            None
        );
        assert_eq!(
            mute.clear_output(&mut [&mut samples], 4, Some(48_000), Some(ROUTE), Some(5))
                .status,
            PostMuteStatus::TailActive
        );
        assert!(!mute.begin_exact(ROUTE, 48_000));
    }
}

#[test]
fn same_rate_cannot_certify_a_post_block_from_another_prepare_epoch() {
    let mut mute = PostMute::default();
    assert!(mute.begin_exact(ROUTE, 48_000));
    let unrelated = Route {
        prepare_epoch: ROUTE.prepare_epoch + 1,
        ..ROUTE
    };
    let mut samples = [0.2; 4];
    assert_eq!(
        mute.clear_output(
            &mut [&mut samples],
            4,
            Some(48_000),
            Some(unrelated),
            Some(1)
        ),
        PostOutputReceipt {
            status: PostMuteStatus::TailActive,
            ready: None
        }
    );
    assert_eq!(samples, [0.0; 4]);
    assert!(!mute.request_quiet_tail_release(ROUTE));
    assert_eq!(
        mute.clear_output(&mut [&mut samples], 4, Some(48_000), Some(ROUTE), Some(2))
            .ready,
        None
    );
}

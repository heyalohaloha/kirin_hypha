use super::*;

const ROUTE: Route = Route {
    plan: 7,
    prepare_epoch: 5,
    exact_pair: 9,
};
const VALID: Option<(Route, u32)> = Some((ROUTE, 48_000));

fn tail() -> (PostMute, StopSignals) {
    let mut mute = PostMute::default();
    assert!(mute.begin_exact(ROUTE, 48_000));
    assert!(mute.pre_stopped(ROUTE, None));
    let signals = StopSignals::default();
    assert!(!signals.request_release());
    signals.pre_stop.store(STOP_INTERRUPTED, Ordering::Release);
    (mute, signals)
}

fn observe(
    mute: &mut PostMute,
    signals: &StopSignals,
    drain: Option<(Route, u32)>,
    value: f32,
) -> PostMuteStatus {
    let mut block = [value; 32];
    let receipt = signals.clear_stopped_tail(mute, drain, 32, &mut [&mut block]);
    assert_eq!(receipt.ready, None);
    if receipt.status == PostMuteStatus::PassThrough {
        assert_eq!(block, [value; 32]);
    } else {
        assert_eq!(block, [0.0; 32]);
    }
    receipt.status
}

#[test]
fn quiet_press_across_an_ineligible_block_requires_two_fresh_quiet_blocks() {
    use PostMuteStatus::{PassThrough, TailActive};
    for audio_returns in [false, true] {
        let (mut mute, signals) = tail();
        assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
        assert!(signals.request_release());
        assert_eq!(observe(&mut mute, &signals, None, 0.1), TailActive);
        assert!(signals.quiet_release.load(Ordering::Acquire));
        // Reversing swap and drain alone loses the press right here:
        // the previous invalid block reset PostMute's quiet evidence.
        assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
        assert!(signals.quiet_release.load(Ordering::Acquire));
        if audio_returns {
            assert_eq!(observe(&mut mute, &signals, VALID, 0.1), TailActive);
            assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
        }
        assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
        assert_eq!(observe(&mut mute, &signals, VALID, 0.2), PassThrough);
        assert!(!signals.quiet_release.load(Ordering::Acquire));
    }
}

#[test]
fn quiet_press_is_not_a_release_for_a_stopped_or_replaced_generation() {
    let (mut mute, old) = tail();
    assert!(old.request_release());
    old.forget_release();
    let (mut next_mute, next) = tail();
    for _ in 0..4 {
        for (m, s) in [(&mut mute, &old), (&mut next_mute, &next)] {
            assert_eq!(observe(m, s, VALID, 0.0), PostMuteStatus::TailActive);
        }
    }
    assert!(old.request_release());
    for _ in 0..4 {
        assert_eq!(
            observe(&mut next_mute, &next, VALID, 0.0),
            PostMuteStatus::TailActive
        );
    }
    assert!(next.request_release());
    assert_eq!(
        observe(&mut next_mute, &next, VALID, 0.0),
        PostMuteStatus::TailActive
    );
    assert_eq!(
        observe(&mut next_mute, &next, VALID, 0.2),
        PostMuteStatus::PassThrough
    );
}

fn render(clock_id: u64, epoch: u64, position: i64) -> ProbeRenderClock {
    ProbeRenderClock {
        source: kirin_measure::CaptureClockSource::AudioRenderTimeline,
        clock_id,
        epoch,
        position,
    }
}

fn ends(signals: &StopSignals, candidate: (u64, u64, i64), native: (u64, u64, i64)) {
    signals
        .candidate_clock
        .store(candidate.0, Ordering::Relaxed);
    signals
        .candidate_epoch
        .store(candidate.1, Ordering::Relaxed);
    signals.candidate_end.store(candidate.2, Ordering::Release);
    signals.native_clock.store(native.0, Ordering::Relaxed);
    signals.native_epoch.store(native.1, Ordering::Relaxed);
    signals.native_end.store(native.2, Ordering::Release);
}

#[test]
fn product_stop_refuses_the_quiet_press_until_the_drain_is_settled() {
    for stop in [
        STOP_WITH_PRODUCT_OUTPUT_UNPROVEN,
        PRODUCT_WAVEFORM_COMPLETED,
    ] {
        let signals = StopSignals::default();
        signals.pre_stop.store(stop, Ordering::Release);
        assert!(
            !signals.request_release(),
            "stop {stop}: no settled drain yet"
        );
        assert!(!signals.quiet_release.load(Ordering::Acquire));
        signals.protected_ready.store(true, Ordering::Release);
        assert!(signals.request_release(), "stop {stop}: settled drain");
        assert!(
            !signals.request_release(),
            "stop {stop}: one press, one release"
        );
        signals.forget_release();
        signals.protected_ready.store(false, Ordering::Release);
        assert!(
            !signals.request_release(),
            "stop {stop}: drain restarted after a seek or gap"
        );
    }
}

#[test]
fn ordinary_stop_keeps_the_existing_quiet_press() {
    for stop in [STOP_INTERRUPTED, STOP_AFTER_WAVEFORM] {
        let signals = StopSignals::default();
        signals.pre_stop.store(stop, Ordering::Release);
        assert!(signals.request_release(), "stop {stop}");
    }
    // A settled protected drain (for example after a format change) may release
    // without a PRE stop; with neither, the quiet press never releases.
    let idle = StopSignals::default();
    assert!(!idle.request_release(), "no PRE stop and no settled drain");
}

#[test]
fn native_end_confirms_the_drain_only_on_the_same_clock_epoch_and_end() {
    let signals = StopSignals::default();
    assert_eq!(
        signals.confirmed_drain(render(3, 4, 0)),
        None,
        "nothing recorded"
    );
    ends(&signals, (3, 4, 48_000), (3, 4, 48_000));
    assert_eq!(signals.confirmed_drain(render(3, 4, 96_000)), Some(48_000));
    // STOP then PLAY gives a new epoch; the old end is no proof for it.
    assert_eq!(signals.confirmed_drain(render(3, 5, 96_000)), None);
    assert_eq!(signals.confirmed_drain(render(8, 4, 96_000)), None);
    // A missing or suppressed native receipt leaves an older native end.
    ends(&signals, (3, 4, 48_000), (3, 4, 47_488));
    assert_eq!(signals.confirmed_drain(render(3, 4, 96_000)), None);
    ends(&signals, (3, 4, 48_000), (3, 5, 48_000));
    assert_eq!(signals.confirmed_drain(render(3, 4, 96_000)), None);
    ends(&signals, (3, 4, 0), (3, 4, 0));
    assert_eq!(
        signals.confirmed_drain(render(3, 4, 96_000)),
        None,
        "zero end is unknown"
    );
}

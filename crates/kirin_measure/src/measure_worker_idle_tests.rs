use super::*;
use crate::store_signal_state;

#[test]
fn worker_and_host_classify_the_same_stale_epoch() {
    let heartbeat = Arc::new(AtomicU32::new(0));
    let ev = LivenessEvaluator::new(heartbeat, live_window());
    let state = crate::SignalStateWord::new(SignalState::Inactive);
    let off = 1_000_000_000;
    ev.publish_host_component_at(&state, false, Some((2, 0, false)), off);
    assert_eq!(load_signal_state(&state), SignalState::Inactive);
    assert_eq!(
        ev.publish_worker_stall_at(&state, false, off + 199_999_999),
        SignalState::Inactive
    );
    assert_eq!(
        ev.publish_worker_stall_at(&state, false, off + 200_000_000),
        SignalState::Bypassed
    );
    ev.publish_host_component_at(&state, true, Some((3, 0, false)), off + 200_000_001);
    assert_eq!(
        ev.publish_worker_stall_at(&state, false, off + 200_000_001),
        SignalState::Inactive
    );
}

#[test]
fn both_non_rt_publishers_read_the_clock_while_serialized() {
    let ev = LivenessEvaluator::new(Arc::new(AtomicU32::new(0)), live_window());
    let state = crate::SignalStateWord::new(SignalState::Inactive);
    let injected_clock = || {
        assert!(matches!(
            ev.host_component.try_lock(),
            Err(std::sync::TryLockError::WouldBlock)
        ));
        Some(1_000_000_000)
    };
    ev.publish_host_component(&state, false, Some((2, 0, false)), injected_clock);
    ev.publish_worker_stall(&state, false, injected_clock);
    assert_eq!(load_signal_state(&state), SignalState::Inactive);
}

#[test]
fn delayed_worker_cannot_roll_back_mature_off_generation() {
    let ev = LivenessEvaluator::new(Arc::new(AtomicU32::new(0)), live_window());
    let state = crate::SignalStateWord::new(SignalState::Inactive);
    let off = 1_000_000_000;
    let generation = Some((2, 0, false));
    ev.publish_host_component_at(&state, false, generation, off);
    let paused_worker_clock = off + 199_999_999;
    assert_eq!(load_signal_state(&state), SignalState::Inactive);
    ev.publish_host_component_at(&state, false, generation, off + 200_000_000);
    assert_eq!(load_signal_state(&state), SignalState::Bypassed);
    assert_eq!(
        ev.publish_worker_stall_at(&state, false, paused_worker_clock),
        SignalState::Bypassed,
        "late same-generation worker sample must not undo the 200 ms crossing"
    );
    assert_eq!(load_signal_state(&state), SignalState::Bypassed);
    ev.publish_host_component_at(&state, true, Some((3, 0, false)), off + 200_000_001);
    let next_off = off + 200_000_002;
    ev.publish_host_component_at(&state, false, Some((4, 0, false)), next_off);
    assert_eq!(
        ev.publish_worker_stall_at(&state, false, next_off + 199_999_999),
        SignalState::Inactive,
        "a new OFF edge has its own grace"
    );
}

#[test]
fn reprepare_started_below_threshold_finishes_grace_without_waiting_for_heartbeat() {
    let heartbeat = Arc::new(AtomicU32::new(0));
    let ev = LivenessEvaluator::new(Arc::clone(&heartbeat), live_window());
    let state = crate::SignalStateWord::new(SignalState::Inactive);
    ev.publish_host_component_at(&state, false, Some((7, 199_999_999, true)), 10);
    assert_eq!(
        ev.publish_worker_stall_at(&state, true, 10),
        SignalState::Inactive
    );
    assert_eq!(
        ev.publish_worker_stall_at(&state, true, 11),
        SignalState::Bypassed
    );
    assert!(
        ev.is_live_at(11),
        "the 400ms callback grace itself is unchanged"
    );
    heartbeat.fetch_add(1, Ordering::Relaxed);
    store_signal_state(&state, SignalState::Active);
    assert_eq!(
        ev.publish_worker_stall_at(&state, true, 12),
        SignalState::Active
    );
}

fn assert_callback_wins(host_publish: bool, callback_state: SignalState) {
    let now = 1_000_000_000;
    let heartbeat = Arc::new(AtomicU32::new(0));
    let ev = LivenessEvaluator::new(Arc::clone(&heartbeat), live_window());
    let state = crate::SignalStateWord::new(SignalState::Inactive);
    let callback = || {
        // Shipping order: signal-state ABI precedes push_samples' heartbeat.
        store_signal_state(&state, callback_state);
        heartbeat.fetch_add(1, Ordering::Relaxed);
    };
    if host_publish {
        // Each host classification differs from the interleaved callback.
        let host_active = callback_state == SignalState::Bypassed;
        let off_age = if host_active { 0 } else { 200_000_000 };
        ev.publish_host_component_before_store(
            &state,
            host_active,
            Some((2, off_age, false)),
            || Some(now),
            callback,
        );
    } else {
        assert_eq!(
            ev.publish_worker_stall_before_store(&state, false, || Some(now), callback),
            callback_state
        );
    }
    assert_eq!(load_signal_state(&state), callback_state);
}

#[test]
fn worker_active_wins_over_stale_store() {
    assert_callback_wins(false, SignalState::Active);
}

#[test]
fn host_active_wins_over_stale_store() {
    assert_callback_wins(true, SignalState::Active);
}

#[test]
fn worker_explicit_bypass_wins_over_stale_store() {
    assert_callback_wins(false, SignalState::Bypassed);
}

#[test]
fn host_explicit_bypass_wins_over_stale_store() {
    assert_callback_wins(true, SignalState::Bypassed);
}

#[test]
fn audio_state_store_wins_before_its_heartbeat_reaches_host_and_worker() {
    let now = 1_000_000_000;
    for host_publish in [false, true] {
        for explicit in [SignalState::Active, SignalState::Bypassed] {
            let heartbeat = Arc::new(AtomicU32::new(0));
            let ev = LivenessEvaluator::new(Arc::clone(&heartbeat), live_window());
            let state = crate::SignalStateWord::new(SignalState::Inactive);
            // This hook models exactly the gap between the production setter and push_samples.
            let audio = || store_signal_state(&state, explicit);
            if host_publish {
                ev.publish_host_component_before_store(
                    &state,
                    true,
                    Some((2, 0, false)),
                    || Some(now),
                    audio,
                );
            } else {
                ev.publish_worker_stall_before_store(&state, false, || Some(now), audio);
            }
            let before_heartbeat = load_signal_state(&state);
            heartbeat.fetch_add(1, Ordering::Relaxed);
            assert_eq!(before_heartbeat, explicit,
                "the signal is already audio-owned while heartbeat is pending (host={host_publish})");
            assert_eq!(load_signal_state(&state), explicit);
        }
    }
}

#[test]
fn rollback_never_replaces_same_value_from_a_new_audio_owner() {
    let heartbeat = Arc::new(AtomicU32::new(0));
    let ev = LivenessEvaluator::new(Arc::clone(&heartbeat), live_window());
    let state = crate::SignalStateWord::new(SignalState::Active);
    let prior = state.snapshot();
    let written = crate::SignalStateWord::with_classification(prior, SignalState::Bypassed);
    assert!(state.set_if_unchanged(prior, written));
    store_signal_state(&state, SignalState::Bypassed);
    heartbeat.fetch_add(1, Ordering::Relaxed);
    assert!(ev.restore_after_callback(&state, 0, written, prior));
    assert_eq!(load_signal_state(&state), SignalState::Bypassed);
    assert_ne!(
        state.snapshot(),
        written,
        "same bits are a different audio owner"
    );
}

#[test]
fn queued_but_unreadable_pcm_waits_instead_of_spinning() {
    assert!(!should_continue_measurement(0, 32));
    assert!(!should_continue_measurement(32, 0));
    assert!(!should_continue_measurement(0, 0));
    assert!(should_continue_measurement(32, 32));
}

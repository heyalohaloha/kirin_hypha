use super::*;
use crate::channel_abi::ChannelLayout;
#[test]
fn only_host_transport_edges_publish_a_start() {
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    let start = || engine.record_take_tracker.transport_start_before(0);
    engine.note_transport_block(false, true, 100, 512, true);
    assert_eq!(start(), None);
    engine.note_transport_block(true, true, 100, 512, false);
    assert_eq!(start(), Some(100));
    engine.note_transport_block(true, true, 612, 512, true);
    assert_eq!(
        start(),
        Some(100),
        "signal availability is not a transport start"
    );
    engine.note_transport_block(true, true, 0, 512, false);
    assert_eq!(
        start(),
        Some(0),
        "loop wrap uses the newest edge even without captured audio"
    );
    engine.record_take_tracker.reset_capture_clock();
    assert_eq!(
        start(),
        None,
        "replacement capture ring cannot reuse the retired edge"
    );
}
#[test]
fn post_transport_abi_preserves_busy_on_silent_bypassed_or_unknown_callbacks() {
    let mut engine = Box::new(KirinHyphaEngine::new(48_000, ChannelLayout::stereo()));
    let handle = engine.as_mut() as *mut KirinHyphaEngine;
    let io_input = Arc::clone(&engine.post_transport_busy_or_unknown);
    let publish =
        |reported, playing| unsafe { kirin_hypha_note_post_transport(handle, reported, playing) };
    let busy = || io_input.load(Ordering::Acquire);

    assert!(busy(), "initial state is not evidence of host stop");
    publish(true, false);
    assert!(
        !busy(),
        "only a reported stop releases this transport guard"
    );
    unsafe {
        crate::signal_state_ffi::kirin_hypha_set_signal_state(handle, KIRIN_SIGNAL_STATE_INACTIVE)
    };
    publish(true, true);
    assert!(
        busy(),
        "transport reporting does not depend on nonzero audio"
    );
    unsafe {
        crate::signal_state_ffi::kirin_hypha_set_signal_state(handle, KIRIN_SIGNAL_STATE_BYPASSED)
    };
    publish(true, true);
    assert!(busy(), "bypassed audio does not imply stop");
    publish(false, false);
    assert!(
        busy(),
        "wrapper bypass or missing transport cannot report stop"
    );
    publish(true, false);
    assert!(!busy(), "a new observed stop supersedes the unknown state");
}

#[test]
fn an_unknown_position_does_not_grant_start_authority() {
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    engine.note_transport_block(true, false, 0, 512, false);
    assert_eq!(engine.record_take_tracker.transport_start_before(0), None);
    engine.note_transport_block(true, true, 512, 512, true);
    assert_eq!(engine.record_take_tracker.transport_start_before(0), None);
}

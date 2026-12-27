use super::*;

#[test]
fn user_action_notice_is_one_shot_and_never_pollutes_persistent_io_error() {
    let engine = KirinHyphaEngine::new(
        48_000,
        kirin_measure::channel_layout::ChannelLayout::stereo(),
    );
    *engine
        .pair_action_notice
        .write()
        .expect("pair action notice lock") = Some("Pair selection changed".to_string());

    assert_eq!(engine.record_error_message(), None);
    assert_eq!(
        engine.drain_pair_action_notice().as_deref(),
        Some("Pair selection changed")
    );
    assert_eq!(engine.drain_pair_action_notice(), None);
    assert_eq!(engine.record_error_message(), None);
}

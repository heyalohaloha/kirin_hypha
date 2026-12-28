/// A revoked serial POST callback with no usable audio shape. No PCM, new
/// observation or quiet proof is accepted here. The last muted block remains
/// muted; the following callback can report ordinary output after retirement.
pub(super) fn post_release_only(
    port: &mut SignalAudioPort<PreparedSignalPost>,
    frames: u32,
) -> (u8, u32) {
    let Some((command, _)) = port.current_for_post_drain() else {
        return (0, 0);
    };
    command.mute_relay.record_post(command.binding, None);
    command.ingress.cancel();
    // An empty callback too: whoever reports "over" here gives the command back.
    if !command.begun || command.mute.is_idle() {
        port.finish_block();
        return (0, 0);
    }
    if frames == 0 {
        return (1, command.held_marks()); // no output, no time
    }
    command
        .mute
        .hold_without_release(command.binding.trial().route);
    command.protected_drain = None;
    command.drain_tick = 0;
    command.auto_quiet.reset();
    command.signals.reset_protected_drain();
    (1, command.held_marks())
}

/// The endpoint's hold says that this output is not muted any more: the user
/// pressed, or the DAW has played for 4 s since PRE stopped. The command has no
/// clock and no press of its own. What it still captures is given up.
pub(super) fn end_post(port: &mut SignalAudioPort<PreparedSignalPost>) {
    let Some((command, _)) = port.current_for_post_drain() else {
        return;
    };
    command.mute_relay.record_post(command.binding, None);
    command.ingress.cancel();
    command.mute.release_now(command.binding.trial().route);
    port.finish_block();
}

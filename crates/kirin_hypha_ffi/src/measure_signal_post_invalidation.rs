/// Unmappable native blocks: the old mute receipt authorizes no more PRE samples.
pub(super) fn invalidate_post_block(port: &mut SignalAudioPort<PreparedSignalPost>) {
    if let Some((command, _)) = port.current_for_post_drain() {
        command.mute_relay.record_post(command.binding, None);
        command.ingress.cancel();
        if command.begun {
            command
                .mute
                .hold_without_release(command.binding.trial().route);
            if command.signals.product.load(Ordering::Acquire) {
                // An offline/unmappable block cannot bridge two fragments of a
                // product drain or consume an earlier user's release request.
                // Keep the old fence and re-earn readiness on live POST blocks.
                command.protected_drain = None;
                command.drain_tick = 0;
                command.auto_quiet.reset();
                command.signals.reset_protected_drain();
            }
        } else {
            port.finish_block();
        }
    }
}
pub(super) fn post_release_render_allowed(port: &mut SignalAudioPort<PreparedSignalPost>) -> bool {
    port.current_for_post_drain()
        .is_some_and(|(command, live)| {
            !live
                && command.begun
                && command.signals.product.load(Ordering::Acquire)
                && command.signals.pre_stop.load(Ordering::Acquire) != 0
        })
}

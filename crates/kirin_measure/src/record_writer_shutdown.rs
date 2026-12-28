/// 別スレッドで Record 停止シグナルを受けたときに writer を即座に閉じる。
pub fn drain_on_shutdown(shutdown: &Arc<AtomicBool>, recording: &mut Option<RecordingCtx>) -> bool {
    use std::sync::atomic::Ordering;
    if shutdown.load(Ordering::Relaxed) {
        if let Some(ctx) = recording.take() {
            writer_close(ctx);
        }
        return true;
    }
    false
}

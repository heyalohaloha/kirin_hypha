use super::*;
use crate::atomic_file::AtomicWritePause;
use std::sync::Arc;
use std::thread;
use std::time::{Duration, Instant};

fn push_spectrum_audio(runtime: &SpectrumRuntime) {
    let block_frames = 256_usize;
    let total_frames = 6_400_usize;
    let mut position = 0_i64;
    while position < total_frames as i64 {
        let frames = block_frames.min(total_frames - position as usize);
        let mut interleaved = Vec::with_capacity(frames * 2);
        for offset in 0..frames {
            let index = position as usize + offset;
            let sample = (std::f32::consts::TAU * 997.0 * index as f32 / 48_000.0).sin() * 0.25;
            interleaved.extend_from_slice(&[sample, sample]);
        }
        assert!(runtime.push_block_from_audio(&interleaved, 2, Some(position)));
        position += frames as i64;
        thread::sleep(Duration::from_millis(1));
    }
    let deadline = Instant::now() + Duration::from_secs(30);
    while Instant::now() < deadline && runtime.try_history().is_none() {
        thread::sleep(Duration::from_millis(2));
    }
    assert!(runtime.try_history().is_some());
}

// A watchdog only keeps a regression from hanging the suite. Success instead
// requires an actual return while the original publisher is still paused;
// the elapsed time is not an asserted product scheduling budget.
#[cfg(not(windows))]
fn completes_while_publisher_is_paused(
    pause: &AtomicWritePause,
    label: &str,
    probe: impl FnOnce() -> bool + Send + 'static,
) {
    let (tx, rx) = std::sync::mpsc::sync_channel(1);
    let worker = thread::spawn(move || {
        let _ = tx.send(probe());
    });
    match rx.recv_timeout(Duration::from_secs(10)) {
        Ok(true) => worker.join().unwrap(),
        outcome => {
            pause.release();
            // A regression or stalled machine must not strand the initial publisher.
            let _ = worker.join();
            panic!("{label} did not succeed before the publisher was released: {outcome:?}");
        }
    }
}

#[test]
#[cfg(not(windows))]
fn filesystem_stalls_never_hold_post_or_pre_session_locks() {
    let temp = tempfile::tempdir().unwrap();
    let pre_dir = temp.path().join("pre");
    let pre_json = pre_dir.join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let target = SpectrumTarget::from_pre_json("pre".to_string(), &pre_json).unwrap();

    let post_runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&post_runtime));
    post.set_post_visible(true);
    let request_pause = AtomicWritePause::install(request_path(&pre_dir));
    let post_for_tick = Arc::clone(&post);
    let target_for_tick = target.clone();
    let post_tick = thread::spawn(move || post_for_tick.post_tick("post", Some(target_for_tick)));
    request_pause.wait_until_entered();
    assert!(post.post_session.try_lock().is_ok());
    thread::sleep(REQUEST_RENEW_INTERVAL + Duration::from_millis(25));
    let rescued_post = Arc::clone(&post);
    let rescue_target = target.clone();
    let rescue_dir = pre_dir.clone();
    completes_while_publisher_is_paused(&request_pause, "POST renew/close", move || {
        let renewed = rescued_post.post_tick("post", Some(rescue_target))
            && validated_request(&rescue_dir, "pre", 48_000, unix_ms_now()).is_some();
        rescued_post.set_post_visible(false);
        renewed
    });
    request_pause.release();
    assert!(!post_tick.join().unwrap());
    drop(request_pause);
    post.shutdown();

    let post_for_pre_runtime =
        SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post_for_pre = SpectrumCoordinator::new(48_000, Arc::clone(&post_for_pre_runtime));
    post_for_pre.set_post_visible(true);
    assert!(post_for_pre.post_tick("post-for-pre", Some(target.clone())));

    let pre_runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let pre = SpectrumCoordinator::new(48_000, Arc::clone(&pre_runtime));
    assert!(pre.pre_tick("pre", &pre_dir));
    push_spectrum_audio(&pre_runtime);
    // The full workspace runs this test beside CPU-heavy engine checks. Renew immediately before
    // injecting the filesystem stall so scheduler delay cannot expire the intentionally short
    // production request lease and turn this into a request-lifetime test.
    assert!(post_for_pre.post_tick("post-for-pre", Some(target.clone())));
    let snapshot_pause = AtomicWritePause::install(snapshot_path(&pre_dir));
    let pre_for_tick = Arc::clone(&pre);
    let pre_dir_for_tick = pre_dir.clone();
    let pre_tick = thread::spawn(move || {
        let deadline = Instant::now() + Duration::from_secs(30);
        while Instant::now() < deadline {
            let active = pre_for_tick.pre_tick("pre", &pre_dir_for_tick);
            if active && read_snapshot(&pre_dir_for_tick).is_some() {
                return true;
            }
            thread::sleep(Duration::from_millis(2));
        }
        false
    });
    snapshot_pause.wait_until_entered();
    assert!(pre.pre_session.try_lock().is_ok());
    thread::sleep(REQUEST_RENEW_INTERVAL + Duration::from_millis(25));
    assert!(post_for_pre.post_tick("post-for-pre", Some(target)));
    let rescued_pre = Arc::clone(&pre);
    let rescue_dir = pre_dir.clone();
    completes_while_publisher_is_paused(&snapshot_pause, "PRE already publishing", move || {
        rescued_pre.pre_tick("pre", &rescue_dir)
    });
    assert!(
        read_snapshot(&pre_dir).is_none(),
        "a second PRE writer must not publish around the first"
    );
    // 送出は 1 つの専用 publisher だけが書く（B-11024）。止まった書込みの間、補助の tick は
    // 待たずに戻り、同じ file を書き直さない。正しい証拠は止めた書込みが済んだ後に届く。
    snapshot_pause.release();
    assert!(pre_tick.join().unwrap());
    assert!(read_snapshot(&pre_dir).is_some());
    drop(snapshot_pause);

    pre.shutdown();
    post_for_pre.shutdown();
    pre_runtime.shutdown_and_join();
    post_for_pre_runtime.shutdown_and_join();
    post_runtime.shutdown_and_join();
}

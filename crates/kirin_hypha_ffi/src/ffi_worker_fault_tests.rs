use super::*;

#[test]
fn malformed_callback_geometry_refuses_before_slice_and_keeps_next_callback_possible() {
    let engine = Box::into_raw(Box::new(KirinHyphaEngine::new(
        48_000,
        ChannelLayout::stereo(),
    )));
    let buffer = [0.5_f32, -0.5];
    let ok = unsafe { kirin_hypha_push_samples(engine, buffer.as_ptr(), usize::MAX, 2) };
    let byte_count_too_large = (isize::MAX as usize / std::mem::size_of::<f32>()) / 2 + 1;
    let byte_limit_ok =
        unsafe { kirin_hypha_push_samples(engine, buffer.as_ptr(), byte_count_too_large, 2) };
    let before = unsafe { (*engine).heartbeat.load(Ordering::Relaxed) };
    let _ = unsafe { kirin_hypha_push_samples(engine, std::ptr::null(), 0, 2) };
    let after = unsafe { (*engine).heartbeat.load(Ordering::Relaxed) };
    unsafe { kirin_hypha_destroy(engine) };
    assert!(!ok && !byte_limit_ok);
    assert_eq!(after, before.wrapping_add(1));
}

#[cfg(panic = "unwind")]
#[test]
fn watchdog_replaces_panicking_initial_worker_without_stalling_callback_heartbeat() {
    use std::{
        sync::mpsc,
        time::{Duration, Instant},
    };
    let (trigger, fault) = mpsc::channel::<()>();
    let fault_seen = Arc::new(AtomicBool::new(false));
    let fault_report = Arc::clone(&fault_seen);
    let initial = std::thread::spawn(move || {
        fault.recv().expect("test owns trigger");
        fault_report.store(true, Ordering::Release);
        panic!("N505 fixture: verified unexpected loss of initial Measure worker");
    });
    let engine = Box::into_raw(Box::new(KirinHyphaEngine::new_with_initial_measure(
        48_000,
        ChannelLayout::stereo(),
        Some(initial),
    )));
    let state = unsafe { &*engine };
    let original_generation = state.measure_worker_generation.load(Ordering::Acquire);
    let slowest = std::cell::Cell::new(Duration::ZERO);
    let beat = || {
        let begun = Instant::now();
        let before = state.heartbeat.load(Ordering::Relaxed);
        let _ = unsafe { kirin_hypha_push_samples(engine, std::ptr::null(), 0, 2) };
        slowest.set(slowest.get().max(begun.elapsed()));
        state.heartbeat.load(Ordering::Relaxed) == before.wrapping_add(1)
    };
    let prior_beat = beat();
    let released = trigger.send(()).is_ok();
    let deadline = Instant::now() + Duration::from_secs(30); // a guard against hanging
    let mut counts = [0_usize; 2];
    let mut beats_ok = true;
    while Instant::now() < deadline {
        let generation = state.measure_worker_generation.load(Ordering::Acquire);
        let replaced = generation != original_generation;
        beats_ok &= beat();
        counts[usize::from(replaced)] += 1;
        if counts[1] >= 4 {
            break;
        }
        std::thread::park_timeout(Duration::from_millis(60));
    }
    let generation = state.measure_worker_generation.load(Ordering::Acquire);
    unsafe { kirin_hypha_destroy(engine) };
    assert!(
        released && fault_seen.load(Ordering::Acquire) && prior_beat && beats_ok && counts[1] >= 4
    );
    assert_eq!(generation, original_generation + 1);
    // The callback itself never waits for the replacement, however long that takes.
    let slowest = slowest.get();
    assert!(
        slowest < Duration::from_secs(1),
        "a callback took {slowest:?}"
    );
    // Initial worker fixture really unwinds and the real Watchdog replaces it;
    // this observes callback heartbeat, not host output PCM nor an IO worker fault.
}

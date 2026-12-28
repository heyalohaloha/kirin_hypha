#[test]
fn detached_vu_owner_rechecks_binding_wake_and_shutdown() {
    use std::sync::mpsc;
    let (tx, rx) = mpsc::channel();
    let bound = Arc::new(AtomicBool::new(false));
    let closed = Arc::new(AtomicBool::new(false));
    let worker_bound = Arc::clone(&bound);
    let worker_closed = Arc::clone(&closed);
    let worker = thread::spawn(move || {
        assert_eq!(next_wait(false, Duration::ZERO), None);
        tx.send("detached").unwrap();
        while !worker_bound.load(SeqCst) && !worker_closed.load(SeqCst) {
            thread::park();
        }
        if worker_closed.load(SeqCst) {
            return;
        }
        assert_eq!(next_wait(true, Duration::ZERO), Some(TICK));
        tx.send("bound").unwrap();
        while !worker_closed.load(SeqCst) {
            thread::park();
        }
        tx.send("closed").unwrap();
    });
    let timeout = Duration::from_secs(5); // test harness watchdog, not a CPU target
    let first = rx.recv_timeout(timeout);
    bound.store(true, SeqCst);
    worker.thread().unpark();
    let second = rx.recv_timeout(timeout);
    closed.store(true, SeqCst);
    worker.thread().unpark();
    let third = rx.recv_timeout(timeout);
    worker.join().unwrap();
    assert_eq!(
        (first, second, third),
        (Ok("detached"), Ok("bound"), Ok("closed"))
    );
}

#[test]
fn missing_binding_is_withdrawn_once_and_resume_gets_its_new_sequence() {
    let route = Mutex::new(Some((7_u64, 203_u64)));
    assert!(withdraw_fast_vu_route(&route));
    assert!(!withdraw_fast_vu_route(&route));
    assert_eq!(*route.lock().unwrap(), None);
    // Model the ordinary owner publishing the independently current route.
    *route.lock().unwrap() = Some((8, 303));
    assert_eq!(*route.lock().unwrap(), Some((8, 303)));
    assert!(withdraw_fast_vu_route(&route));
}

#[test]
fn bound_watch_budget_leaves_margin_without_polling_a_detached_worker() {
    for elapsed in [0, 1, 4, 8, 11, 12, 60] {
        let spent = Duration::from_millis(elapsed);
        assert_eq!(next_wait_for_sample(false, false, spent), None);
        assert_eq!(next_wait_for_sample(false, true, spent), None);
        assert_eq!(
            next_wait_for_sample(true, false, spent),
            next_wait(true, spent)
        );
        assert_eq!(
            next_wait_for_sample(true, true, spent),
            Some(Duration::from_millis(12u64.saturating_sub(elapsed).max(1)))
        );
    }
}

#[test]
fn scheduled_sender_or_draw_frames_do_not_replace_new_source_blocks() {
    // This is a no-wait synthetic source budget, not measured DAW, filesystem, IPC or display time.
    // The current reader used for comparison requests a 16 ms poll; its execution can take longer.
    let observed_poll_ms = 16.0_f64;
    let model_draw_ms = 1000.0_f64 / 60.0;
    let sender = next_wait_for_sample(true, true, Duration::ZERO)
        .unwrap()
        .as_millis() as f64;
    assert_eq!(sender, 12.0);
    let source_hz = |frames: f64| 48_000.0 / frames;
    let envelope =
        |frames: f64| 1000.0 / source_hz(frames) + sender + observed_poll_ms + model_draw_ms;
    assert!(source_hz(256.0) > 30.0 && envelope(256.0) < 100.0);
    assert!(source_hz(2048.0) < 30.0 && envelope(2048.0) < 100.0);
    assert!(source_hz(4096.0) < 30.0 && envelope(4096.0) > 100.0);
    assert_eq!(next_wait_for_sample(false, true, Duration::ZERO), None);
}

include!("fast_vu_wire_needle_tests.rs");

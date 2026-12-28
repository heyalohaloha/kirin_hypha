#[test]
fn n1811_pending_copy_never_exposes_signal_identity_or_new_pair() {
    let root = tempfile::tempdir().unwrap();
    let (_, original) = super::instance_identity_lease::InstanceIdentityLease::acquire(
        root.path(),
        "post",
        "saved-pending",
    )
    .unwrap();
    let engine = super::KirinHyphaEngine::new(48000, crate::ChannelLayout::stereo());
    engine.set_identity(
        "saved-pending".into(),
        "project".into(),
        "session".into(),
        "name".into(),
    );
    assert!(!engine
        .identity
        .lock()
        .unwrap()
        .claim_at(root.path(), "post"));
    assert!(engine.identity_snapshot().instance_id.is_empty());
    let handle = &engine as *const super::KirinHyphaEngine as *mut super::KirinHyphaEngine;
    let mut project = [42u8; 65];
    let mut instance = [43u8; 65];
    let mut read =
        || unsafe { super::kirin_hypha_signal_identity_read(handle, &mut project, &mut instance) };
    assert_eq!(read(), 0);
    {
        // In use for a moment is not "no identity": the caller asks again on the next tick.
        let _busy = engine.identity.lock().unwrap();
        assert_eq!(read(), 2);
    }
    assert_eq!(read(), 0);
    assert_eq!(project, [42; 65]);
    assert_eq!(instance, [43; 65]);
    let mut out: super::KirinIdentityV2 = unsafe { std::mem::zeroed() };
    assert!(!unsafe { super::kirin_hypha_get_identity_v2(handle, &mut out) });
    assert!(!engine.set_pair_candidate("some-pre"));
    assert!(!engine.restore_pair_candidate("project", "some-pre"));
    drop(original);
    let deadline = std::time::Instant::now() + std::time::Duration::from_secs(30);
    loop {
        if engine
            .identity
            .lock()
            .unwrap()
            .claim_at(root.path(), "post")
        {
            break;
        }
        assert!(std::time::Instant::now() < deadline);
        std::thread::yield_now();
    }
    assert!(unsafe { super::kirin_hypha_get_identity_v2(handle, &mut out) });
    assert_eq!(engine.identity_snapshot().instance_id, "saved-pending");
    engine.identity.lock().unwrap().project_hash = "project".into();
    let mut read =
        || unsafe { super::kirin_hypha_signal_identity_read(handle, &mut project, &mut instance) };
    assert_eq!(read(), 1);
    {
        let _busy = engine.identity.lock().unwrap();
        assert_eq!(read(), 2);
    }
    assert_eq!(&instance[..13], b"saved-pending");
}

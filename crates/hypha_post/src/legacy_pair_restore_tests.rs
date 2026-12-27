//! 保存状態を適用する時点と、GUI・IO の書込みの順序を固定して照合する。
use super::*;

#[test]
fn stop_save_then_restore_current_pair_beats_held_selection() {
    let params = HyphaPostParams::default();
    let slot = Mutex::new(Some(selected("a")));
    let record = RecordStateMachine::new();
    let initialize = || checkpoint_or_hold(&params, &slot, record.is_recording());
    let mut live = params.serialize_fields();
    live.insert("pair_pre_name".into(), "\"mix\"".into());
    live.insert("pair_claimed_at".into(), "1.0".into());
    let mut other = live.clone();
    other.insert("pair_pre_name".into(), "\"master\"".into());
    other.insert("pair_claimed_at".into(), "3.0".into());
    params.deserialize_fields(&live);
    initialize();
    for read_back in [true, false] {
        record.try_enter_record(kirin_measure::License::Os).unwrap();
        params.deserialize_fields(&other);
        initialize();
        initialize();
        assert!(record.is_recording());
        assert!(slot.lock().unwrap().is_some());
        assert_eq!(params.serialize_fields(), live);
        record.exit_record();
        let saved = params.serialize_fields();
        assert_eq!(saved, live);
        if read_back {
            params.deserialize_fields(&saved);
        }
        initialize();
        initialize();
        assert_eq!(
            params.serialize_fields(),
            if read_back {
                live.clone()
            } else {
                other.clone()
            }
        );
        assert_eq!(slot.lock().unwrap().is_some(), read_back);
    }
}

#[test]
fn held_restore_excludes_gui_and_io_until_publication() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    *f.name.write().unwrap() = "master".into();
    hold(&f, true);
    let old = f.now();
    let release = f.release();
    std::thread::scope(|scope| {
        checkpoint_or_hold_restored(&f.name, &f.claimed_at, &f.slot, &f.revision, false, || {
            let (tx, rx) = std::sync::mpsc::sync_channel(0);
            let gui = &f;
            scope.spawn(move || {
                assert!(matches!(
                    gui.name.try_write(),
                    Err(std::sync::TryLockError::WouldBlock)
                ));
                tx.send(()).unwrap();
                gui.gui_select("drums", 7.0);
            });
            rx.recv().unwrap();
            assert!(f.claimed_at.try_write().is_err());
            assert!(!release("mix", old));
        });
    });
    assert_eq!(f.now(), old + 2);
    hold(&f, false);
    assert_eq!(*f.name.read().unwrap(), "drums");
    assert!(!release("mix", old));
}

#[test]
fn same_tuple_after_gui_or_release_round_trip_invalidates_hold() {
    for release in [false, true] {
        let f = Fixture::new("mix", 1.0);
        f.checkpoint();
        *f.name.write().unwrap() = "master".into();
        hold(&f, true);
        if release {
            assert!(f.release()("mix", f.now()));
        } else {
            f.gui_select("other", 2.0);
        }
        f.gui_select("mix", 1.0);
        *f.slot.lock().unwrap() = Some(selected("b"));
        hold(&f, false);
        assert_eq!(*f.name.read().unwrap(), "mix");
        assert_eq!(
            f.slot.lock().unwrap().as_ref().unwrap().project_dir,
            std::path::Path::new("b")
        );
    }
}

#[test]
fn identical_first_field_blocks_old_release_until_checkpoint() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    let pair = PairFields {
        name: f.name.clone(),
        claimed_at: f.claimed_at.clone(),
        revision: f.revision.clone(),
    };
    let sampled = f.now();
    let release = f.release();
    let check = || {
        assert_ne!(
            io_generation(&f) & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT,
            0
        );
        assert!(!release("mix", sampled));
        assert!(f.slot.lock().unwrap().is_some());
    };
    for (name, stamp) in [
        (Some("mix".into()), None),
        (None, Some(1.0)),
        (Some("mix".into()), Some(3.0)),
    ] {
        pair.restore(name, stamp, check);
        check();
        f.checkpoint();
    }
    assert!(!release("mix", sampled));
    assert!(release("mix", f.now()));
}

#[test]
fn same_live_restore_during_record_cancels_an_earlier_hold() {
    let params = HyphaPostParams::default();
    let slot = Mutex::new(Some(selected("a")));
    *params.pair.name.write().unwrap() = "mix".into();
    checkpoint_or_hold(&params, &slot, false);
    let live = params.serialize_fields();
    let mut different = live.clone();
    different.insert("pair_pre_name".into(), "\"master\"".into());
    params.deserialize_fields(&different);
    checkpoint_or_hold(&params, &slot, true);
    params.deserialize_fields(&live);
    checkpoint_or_hold(&params, &slot, true);
    checkpoint_or_hold(&params, &slot, false);
    assert_eq!(params.serialize_fields(), live);
    assert!(slot.lock().unwrap().is_some());
}

#[test]
fn legacy_name_only_and_invalid_stamp_preserve_the_last_valid_claim() {
    let params = HyphaPostParams::default();
    let slot = Mutex::new(Some(selected("a")));
    *params.pair.claimed_at.write().unwrap() = 7.0;
    let mut legacy = BTreeMap::from([("pair_pre_name".into(), "\"mix \"".into())]);
    params.deserialize_fields(&legacy);
    checkpoint_or_hold(&params, &slot, false);
    assert_eq!(*params.pair.name.read().unwrap(), "mix");
    legacy.insert("pair_pre_name".into(), "\"bass\"".into());
    legacy.insert("pair_claimed_at".into(), "invalid".into());
    params.deserialize_fields(&legacy);
    checkpoint_or_hold(&params, &slot, false);
    assert_eq!(*params.pair.name.read().unwrap(), "bass");
    assert_eq!(*params.pair.claimed_at.read().unwrap(), 7.0);
    assert!(slot.lock().unwrap().is_none());
}

#[test]
fn close_after_stop_saves_only_the_live_pair_and_drops_the_hold() {
    let (saved, old_revision) = {
        let params = HyphaPostParams::default();
        let slot = Mutex::new(Some(selected("a")));
        let record = RecordStateMachine::new();
        let mut live = params.serialize_fields();
        live.insert("pair_pre_name".into(), "\"mix\"".into());
        live.insert("pair_claimed_at".into(), "1.0".into());
        params.deserialize_fields(&live);
        checkpoint_or_hold(&params, &slot, record.is_recording());
        record.try_enter_record(kirin_measure::License::Os).unwrap();
        // 名前が同じで時刻だけ違う復元も、保存時に混ざってはいけない。
        let mut newer = live.clone();
        newer.insert("pair_claimed_at".into(), "3.0".into());
        params.deserialize_fields(&newer);
        checkpoint_or_hold(&params, &slot, record.is_recording());
        assert!(params.pair.revision.held().is_some());
        record.exit_record();
        let saved = params.serialize_fields();
        assert_eq!(saved, live);
        (saved, Arc::downgrade(&params.pair.revision))
    };
    assert!(old_revision.upgrade().is_none());
    let reopened = HyphaPostParams::default();
    reopened.deserialize_fields(&saved);
    let slot = Mutex::new(None);
    for _ in 0..2 {
        checkpoint_or_hold(&reopened, &slot, false);
        assert_eq!(reopened.serialize_fields(), saved);
        assert!(reopened.pair.revision.held().is_none());
    }
}

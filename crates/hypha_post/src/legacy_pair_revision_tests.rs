//! Tests for the plain legacy-editor binding revision (split out to keep the module under 500 lines).
use super::*;

fn selected(project: &str) -> LatchedPre {
    named("mix", project)
}

fn named(name: &str, project: &str) -> LatchedPre {
    LatchedPre {
        name: name.into(),
        instance_id: "same".into(),
        project_dir: project.into(),
        pre_json: format!("{project}/same/pre.json").into(),
        daw_session_id: None,
        host_process_id: None,
        readiness: kirin_measure::LatchedPreReadiness::Confirmed,
    }
}

struct Fixture {
    record: Arc<RecordStateMachine>,
    name: Arc<RwLock<String>>,
    claimed_at: Arc<RwLock<f64>>,
    recording: Arc<Mutex<Option<String>>>,
    slot: Arc<Mutex<Option<LatchedPre>>>,
    revision: Arc<LegacyPairRevision>,
}

impl Fixture {
    fn new(name: &str, claimed_at: f64) -> Self {
        Self {
            record: Arc::new(RecordStateMachine::new()),
            name: Arc::new(RwLock::new(name.into())),
            claimed_at: Arc::new(RwLock::new(claimed_at)),
            recording: Arc::new(Mutex::new(None)),
            slot: Arc::new(Mutex::new(Some(selected("a")))),
            revision: Arc::new(LegacyPairRevision::new(4)),
        }
    }
    fn release(&self) -> kirin_measure::ReleasePairBindingIfCurrentFn {
        release_callback(
            &self.record,
            &self.name,
            &self.claimed_at,
            &self.recording,
            &self.slot,
            &self.revision,
        )
    }
    fn checkpoint(&self) {
        hold(self, false);
    }
    /// The GUI selector path: one write guard over the tuple and the revision.
    fn gui_select(&self, name: &str, claimed_at: f64) {
        let mut selector = self.name.write().unwrap();
        *selector = name.into();
        *self.claimed_at.write().unwrap() = claimed_at;
        advance_to(&self.revision, &selector, claimed_at);
    }
    fn now(&self) -> u64 {
        self.revision.load(Ordering::Acquire)
    }
}

#[test]
fn newer_same_name_legacy_binding_survives_stale_local_release() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    let sampled = f.now();
    let release = f.release();
    {
        let selector = f.name.write().unwrap();
        *f.slot.lock().unwrap() = Some(selected("b"));
        advance_to(&f.revision, &selector, 1.0);
    }
    assert!(!release("mix", sampled));
    assert_eq!(
        f.slot.lock().unwrap().as_ref().unwrap().project_dir,
        std::path::Path::new("b")
    );
    assert!(release("mix", sampled + 1));
    assert!(f.slot.lock().unwrap().is_none());
    assert_eq!(f.now(), sampled + 2);
}

#[test]
fn restored_same_name_with_new_claim_time_outdates_a_stale_release() {
    let f = Fixture::new("mix ", 1.0);
    f.checkpoint();
    assert_eq!(f.name.read().unwrap().as_str(), sanitize_name("mix "));
    let sampled = f.now();
    f.checkpoint();
    assert_eq!(f.now(), sampled, "same tuple, same binding");
    *f.claimed_at.write().unwrap() = 2.0;
    f.checkpoint();
    let release = f.release();
    let restored_name = f.name.read().unwrap().clone();
    assert!(!release(&restored_name, sampled));
    assert!(f.slot.lock().unwrap().is_some());
    assert!(release(&restored_name, f.now()));
}

#[test]
fn restore_back_to_the_initialized_tuple_after_a_gui_selection_moves_the_revision() {
    // v392g ⑤ row 1: initialize (mix,t1) -> GUI (mix,t2) -> restore (mix,t1).
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    f.gui_select("mix", 2.0);
    let sampled_on_gui_binding = f.now();
    *f.claimed_at.write().unwrap() = 1.0;
    f.checkpoint();
    assert_eq!(
        f.now(),
        sampled_on_gui_binding + 1,
        "the restored binding is new"
    );
    assert!(!f.release()("mix", sampled_on_gui_binding));
    assert!(f.slot.lock().unwrap().is_some());
}

#[test]
fn reinitialize_on_the_live_gui_tuple_keeps_the_revision() {
    // v392g ⑤ row 2: initialize (mix,t1) -> GUI (mix,t2) -> initialize again (mix,t2).
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    f.gui_select("mix", 2.0);
    let live = f.now();
    f.checkpoint();
    assert_eq!(
        f.now(),
        live,
        "the same live binding keeps the Record revision"
    );
}

#[test]
fn restored_fields_before_checkpoint_refuse_an_old_same_name_release() {
    // v392g ⑤: restore writes the fields; the old IO samples before initialize checkpoints.
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    let sampled = f.now();
    *f.claimed_at.write().unwrap() = 3.0;
    assert!(
        !f.release()("mix", sampled),
        "unchecked restored fields are newer"
    );
    assert!(f.slot.lock().unwrap().is_some());
    f.checkpoint();
    assert!(f.release()("mix", f.now()));
}

#[test]
fn poisoned_claim_time_is_read_as_the_current_value() {
    let f = Fixture::new("mix", 1.0);
    let poison = Arc::clone(&f.claimed_at);
    let _ = std::thread::spawn(move || {
        let _guard = poison.write().unwrap();
        panic!("poison the claim time");
    })
    .join();
    f.checkpoint();
    let live = f.now();
    f.checkpoint();
    assert_eq!(f.now(), live);
    assert!(f.release()("mix", live));
}

fn io_generation(f: &Fixture) -> u64 {
    generation_for_io(&f.revision, &f.name, &f.claimed_at)
}

#[test]
fn half_restored_tuple_is_unsettled_and_never_stable() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    let settled = io_generation(&f);
    assert_eq!(settled & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT, 0);
    assert_eq!(io_generation(&f), settled);
    // A restore wrote the selector but not yet its timestamp.
    *f.name.write().unwrap() = "other".into();
    let (a, b) = (io_generation(&f), io_generation(&f));
    assert_ne!(a & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT, 0);
    assert_ne!(
        a, b,
        "two reads of a half-restored tuple are never one stable observation"
    );
    assert!(!(f.release())("other", f.now()));
    *f.claimed_at.write().unwrap() = 2.0;
    assert_ne!(
        io_generation(&f) & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT,
        0
    );
    f.checkpoint();
    let next = io_generation(&f);
    assert_eq!(next & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT, 0);
    assert_ne!(next, settled);
}

#[test]
fn release_then_cleanup_then_initialize_keeps_one_unselected_tuple() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    assert!((f.release())("mix", f.now()));
    assert_eq!(*f.claimed_at.read().unwrap(), 0.0);
    let released = f.now();
    // Display cleanup writes 0 again; a later initialize sees the same unselected binding.
    *f.claimed_at.write().unwrap() = 0.0;
    f.checkpoint();
    assert_eq!(f.now(), released);
    assert_eq!(io_generation(&f), released);
}

#[test]
fn unnamed_exact_pre_restore_of_the_time_only_is_a_new_binding() {
    // v392k 直す 4: the exact PRE itself is unnamed, so the first checkpoint keeps it.
    let f = Fixture::new("", 1.0);
    *f.slot.lock().unwrap() = Some(named("", "a"));
    f.checkpoint();
    assert!(
        f.slot.lock().unwrap().is_some(),
        "the unnamed exact PRE stays"
    );
    assert_eq!(
        io_generation(&f) & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT,
        0
    );
    *f.claimed_at.write().unwrap() = 2.0;
    assert_ne!(
        io_generation(&f) & kirin_measure::PAIR_GENERATION_UNSETTLED_BIT,
        0
    );
    let before = f.now();
    f.checkpoint();
    assert_ne!(f.now(), before, "the time-only restore is a new binding");
    assert!(
        f.slot.lock().unwrap().is_some(),
        "the same (empty) name keeps its exact PRE"
    );
}

fn hold(f: &Fixture, recording: bool) {
    checkpoint_or_hold_restored(
        &f.name,
        &f.claimed_at,
        &f.slot,
        &f.revision,
        recording,
        || {},
    );
}

#[test]
fn restore_of_another_name_during_record_keeps_the_recording_pre_until_record_ends() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    let recording_with = f.now();
    let settled = io_generation(&f);
    for restored in ["master", ""] {
        *f.name.write().unwrap() = restored.into();
        *f.claimed_at.write().unwrap() = 3.0;
        hold(&f, true);
        assert_eq!(
            f.name.read().unwrap().as_str(),
            "mix",
            "the live selector stays"
        );
        assert_eq!(*f.claimed_at.read().unwrap(), 1.0);
        assert!(f.slot.lock().unwrap().is_some(), "the exact PRE stays");
        assert_eq!(f.now(), recording_with);
        assert_eq!(io_generation(&f), settled, "the IO stays settled");
    }
    // Outside Record the held selector (the latest restore) becomes the binding.
    hold(&f, false);
    assert_eq!(f.name.read().unwrap().as_str(), "");
    assert_eq!(*f.claimed_at.read().unwrap(), 3.0);
    assert!(
        f.slot.lock().unwrap().is_none(),
        "another name is resolved again"
    );
    assert_ne!(f.now(), recording_with);
    hold(&f, false);
    assert_eq!(
        f.name.read().unwrap().as_str(),
        "",
        "held once, applied once"
    );
}

#[test]
fn reinitialize_without_restore_during_record_keeps_the_held_selector() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    *f.name.write().unwrap() = "master".into();
    hold(&f, true);
    hold(&f, true); // the host re-initializes without restoring anything
    assert_eq!(f.name.read().unwrap().as_str(), "mix");
    let before = f.now();
    hold(&f, false);
    assert_eq!(f.name.read().unwrap().as_str(), "master");
    assert!(f.slot.lock().unwrap().is_none());
    assert_ne!(f.now(), before);
}

#[test]
fn a_state_restored_after_record_wins_over_the_held_one() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    *f.name.write().unwrap() = "master".into();
    hold(&f, true);
    // Record ended; the host restores another state before initializing.
    *f.name.write().unwrap() = "bass".into();
    *f.claimed_at.write().unwrap() = 5.0;
    hold(&f, false);
    assert_eq!(f.name.read().unwrap().as_str(), "bass");
    assert_eq!(*f.claimed_at.read().unwrap(), 5.0);
    let bound = f.now();
    hold(&f, false);
    assert_eq!(
        f.name.read().unwrap().as_str(),
        "bass",
        "nothing held is left"
    );
    assert_eq!(f.now(), bound);
}

#[test]
fn restore_that_only_sanitizes_to_the_live_name_during_record_keeps_the_io_settled() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    let settled = io_generation(&f);
    *f.name.write().unwrap() = "mix ".into();
    hold(&f, true);
    assert_eq!(f.name.read().unwrap().as_str(), "mix");
    assert_eq!(io_generation(&f), settled, "the IO stays settled");
    assert!(f.slot.lock().unwrap().is_some());
    let before = f.now();
    hold(&f, false);
    assert_eq!(f.now(), before, "nothing was held");
}

#[test]
fn a_selection_made_after_record_outdates_the_held_restore() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    *f.name.write().unwrap() = "master".into();
    hold(&f, true);
    // Record ends and the user picks another PRE before the host initializes again.
    f.gui_select("bass", 4.0);
    *f.slot.lock().unwrap() = Some(named("bass", "b"));
    let chosen = f.now();
    hold(&f, false);
    assert_eq!(
        f.name.read().unwrap().as_str(),
        "bass",
        "the later choice stays"
    );
    assert_eq!(*f.claimed_at.read().unwrap(), 4.0);
    assert!(f.slot.lock().unwrap().is_some());
    assert_eq!(f.now(), chosen);
}

#[test]
fn a_release_after_record_outdates_the_held_restore() {
    let f = Fixture::new("mix", 1.0);
    f.checkpoint();
    *f.name.write().unwrap() = "master".into();
    hold(&f, true);
    assert!((f.release())("mix", f.now()));
    let released = f.now();
    hold(&f, false);
    assert_eq!(f.name.read().unwrap().as_str(), "");
    assert_eq!(f.now(), released);
}

#[path = "legacy_pair_restore_tests.rs"]
mod restore;

use super::runtime::stable_record_generation;
use super::{PostObservation, PostObservationRuntime, PostPairObservationDeps};
use crate::delta::DeltaResult;
use crate::io_thread_post::analysis::PostAnalysisEndpoints;
use crate::pairing_scope::{LatchedPre, LatchedPreReadiness};
use crate::storage::PlatformPaths;
use crate::{PairOwnershipLease, RecordStateMachine, SignalState};
use std::fs;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};

#[test]
fn record_display_requires_one_unchanged_record_generation() {
    assert_eq!(stable_record_generation(7, true, 7), Some(7));
    assert_eq!(stable_record_generation(7, true, 8), None);
    assert_eq!(stable_record_generation(7, false, 7), None);
}

#[test]
fn confirmed_self_check_release_is_published_in_the_same_observation_tick() {
    run_confirmed_release_fixture(false);
}

#[test]
fn old_local_conflict_samples_do_not_count_in_a_reloaded_binding() {
    run_confirmed_release_fixture(true);
}

fn run_confirmed_release_fixture(reloaded: bool) {
    let suffix = uuid::Uuid::new_v4();
    let project = format!("observation-project-{suffix}");
    let post = format!("observation-post-{suffix}");
    let foreign_post = format!("observation-foreign-{suffix}");
    let pre = format!("observation-pre-{suffix}");
    let kirin_root = PlatformPaths::current_kirin_tmp_root();
    let project_dir = kirin_root.join(&project);
    let _ = fs::remove_dir_all(&project_dir);

    let foreign = PairOwnershipLease::new();
    let foreign_dir = project_dir.join(&foreign_post);
    fs::create_dir_all(&foreign_dir).unwrap();
    assert_eq!(
        foreign
            .commit_claimed_binding_if(
                &kirin_root,
                Some(&foreign_dir),
                Some(&pre),
                &project,
                &foreign_post,
                2.0,
                || true,
                || Some(()),
            )
            .unwrap(),
        Some(())
    );

    let instance_id = Arc::new(RwLock::new(post.clone()));
    let project_hash = Arc::new(RwLock::new(project.clone()));
    let daw_session_id = Arc::new(RwLock::new(format!("observation-daw-{suffix}")));
    let record_sm = Arc::new(RecordStateMachine::new());
    let post_result = Arc::new(Mutex::new(crate::MeasureResult::default()));
    let delta_result = Arc::new(Mutex::new(DeltaResult::default()));
    let signal_state = Arc::new(crate::SignalStateWord::new(SignalState::Inactive));
    let is_playing = Arc::new(AtomicBool::new(false));
    let paired_pre_target = Arc::new(Mutex::new(Some(pre.clone())));
    let pair_pre_name = Arc::new(RwLock::new("PRE-A".to_string()));
    let pair_claimed_at = Arc::new(RwLock::new(1.0));
    let pair_release_notice = Arc::new(RwLock::new(None));
    let latched_pre = Arc::new(Mutex::new(Some(LatchedPre {
        name: "PRE-A".to_string(),
        instance_id: pre,
        project_dir: project_dir.clone(),
        pre_json: project_dir.join("unused-pre.json"),
        daw_session_id: Some(daw_session_id.read().unwrap().clone()),
        host_process_id: Some(crate::current_host_process_id()),
        readiness: LatchedPreReadiness::Confirmed,
    })));
    let release_pair_name = Arc::clone(&pair_pre_name);
    let release_latch = Arc::clone(&latched_pre);
    let release_target = Arc::clone(&paired_pre_target);
    let generation = Arc::new(AtomicU64::new(7));
    let release_generation = generation.clone();
    let read_generation = generation.clone();
    let release = Arc::new(move |expected_name: &str, expected_generation: u64| {
        if expected_name != "PRE-A"
            || expected_generation != release_generation.load(Ordering::Acquire)
        {
            return false;
        }
        *release_pair_name.write().unwrap() = String::new();
        *release_latch.lock().unwrap() = None;
        *release_target.lock().unwrap() = None;
        release_generation.fetch_add(1, Ordering::Release);
        true
    });
    let start = Instant::now();
    let mut observation = PostObservation::new(
        PostObservationRuntime {
            instance_id,
            project_hash,
            daw_session_id,
            record_sm,
            post_result,
            post_layout: crate::plugin_data::MeasurementLayout::new(
                crate::channel_layout::ChannelLayout::stereo(),
            ),
            delta_result,
            signal_state,
            is_playing,
            comparison_audition_active: Arc::new(AtomicBool::new(false)),
            watch_display: None,
        },
        PostPairObservationDeps {
            paired_pre_target,
            pair_pre_name: Arc::clone(&pair_pre_name),
            pair_binding_generation: Arc::new(move || read_generation.load(Ordering::Acquire)),
            release_pair_binding_if_current: release,
            pair_claimed_at: Arc::clone(&pair_claimed_at),
            pair_release_notice: Arc::clone(&pair_release_notice),
            pair_owner: Arc::new(PairOwnershipLease::new()),
            latched_pre: Arc::clone(&latched_pre),
        },
        PostAnalysisEndpoints::new(None, None),
        start,
    );

    assert_eq!(observation.service_at(start).pair_pre_name, "PRE-A");
    assert_eq!(
        observation
            .service_at(start + Duration::from_secs(1))
            .pair_pre_name,
        "PRE-A"
    );
    let release_at = if reloaded {
        // Reload the same ordinary pair; the display text and claim timestamp can stay.
        generation.store(8, Ordering::Release);
        for second in [2, 3] {
            assert_eq!(
                observation
                    .service_at(start + Duration::from_secs(second))
                    .pair_pre_name,
                "PRE-A"
            );
            assert!(pair_release_notice.read().unwrap().is_none());
        }
        4
    } else {
        2
    };
    let released = observation.service_at(start + Duration::from_secs(release_at));
    assert!(released.pair_pre_name.is_empty());
    assert!(pair_pre_name.read().unwrap().is_empty());
    assert!(latched_pre.lock().unwrap().is_none());
    assert_eq!(*pair_claimed_at.read().unwrap(), 0.0);
    assert_eq!(
        pair_release_notice.read().unwrap().as_deref(),
        Some("PRE already in use")
    );

    let post_json: serde_json::Value =
        serde_json::from_slice(&fs::read(project_dir.join(&post).join("post.json")).unwrap())
            .unwrap();
    assert_eq!(post_json["pair_pre_name"], "");
    assert_eq!(post_json["paired_pre_instance_id"], "");
    assert_eq!(post_json["pair_claimed_at"], 0.0);

    drop(observation);
    drop(foreign);
    fs::remove_dir_all(project_dir).unwrap();
}

#[test]
fn claim_uses_the_tuple_written_to_watch_not_a_later_reselection() {
    let suffix = uuid::Uuid::new_v4();
    let project = format!("claim-tuple-project-{suffix}");
    let post = format!("claim-tuple-post-{suffix}");
    let pre_a = format!("claim-tuple-pre-a-{suffix}");
    let pre_b = format!("claim-tuple-pre-b-{suffix}");
    let kirin_root = PlatformPaths::current_kirin_tmp_root();
    let project_dir = kirin_root.join(&project);
    let _ = fs::remove_dir_all(&project_dir);
    let daw = format!("claim-tuple-daw-{suffix}");
    let latch = |name: &str, instance_id: &str| LatchedPre {
        name: name.to_string(),
        instance_id: instance_id.to_string(),
        project_dir: project_dir.clone(),
        pre_json: project_dir.join("unused-pre.json"),
        daw_session_id: Some(daw.clone()),
        host_process_id: Some(crate::current_host_process_id()),
        readiness: LatchedPreReadiness::Confirmed,
    };
    let pair_pre_name = Arc::new(RwLock::new("PRE-A".to_string()));
    let pair_claimed_at = Arc::new(RwLock::new(1.0));
    let latched_pre = Arc::new(Mutex::new(Some(latch("PRE-A", &pre_a))));
    let generation = Arc::new(AtomicU64::new(7));
    let read_generation = generation.clone();
    let start = Instant::now();
    let mut observation = PostObservation::new(
        PostObservationRuntime {
            instance_id: Arc::new(RwLock::new(post.clone())),
            project_hash: Arc::new(RwLock::new(project.clone())),
            daw_session_id: Arc::new(RwLock::new(daw.clone())),
            record_sm: Arc::new(RecordStateMachine::new()),
            post_result: Arc::new(Mutex::new(crate::MeasureResult::default())),
            post_layout: crate::plugin_data::MeasurementLayout::new(
                crate::channel_layout::ChannelLayout::stereo(),
            ),
            delta_result: Arc::new(Mutex::new(DeltaResult::default())),
            signal_state: Arc::new(crate::SignalStateWord::new(SignalState::Inactive)),
            is_playing: Arc::new(AtomicBool::new(false)),
            comparison_audition_active: Arc::new(AtomicBool::new(false)),
            watch_display: None,
        },
        PostPairObservationDeps {
            paired_pre_target: Arc::new(Mutex::new(Some(pre_a.clone()))),
            pair_pre_name: Arc::clone(&pair_pre_name),
            pair_binding_generation: Arc::new(move || read_generation.load(Ordering::Acquire)),
            release_pair_binding_if_current: Arc::new(|_: &str, _: u64| false),
            pair_claimed_at: Arc::clone(&pair_claimed_at),
            pair_release_notice: Arc::new(RwLock::new(None)),
            pair_owner: Arc::new(PairOwnershipLease::new()),
            latched_pre: Arc::clone(&latched_pre),
        },
        PostAnalysisEndpoints::new(None, None),
        start,
    );
    let root = observation.snapshot.kirin_root().to_path_buf();
    let identity = observation.runtime.identity_snapshot();
    let location = observation.snapshot.prepare(&identity);
    let written_a = observation
        .pair
        .observe_binding(start, &root, &observation.runtime, &identity)
        .expect("PRE A is the tuple written to Watch");

    // The GUI reselects B after Watch I/O but before the claim timestamp moves.
    *latched_pre.lock().unwrap() = Some(latch("PRE-B", &pre_b));
    *pair_pre_name.write().unwrap() = "PRE-B".to_string();
    generation.store(8, Ordering::Release);
    observation
        .pair
        .publish_claim(&root, &location.instance_dir, &written_a, true, &identity);
    let host = crate::current_host_process_id();
    assert!(crate::read_pair_claim(&root, host, &pre_b).is_none());
    assert!(crate::read_pair_claim(&root, host, &pre_a).is_none());

    // The completed reselection is still claimed from its own written tuple.
    *pair_claimed_at.write().unwrap() = 2.0;
    std::thread::sleep(Duration::from_millis(1100));
    let written_b = observation
        .pair
        .observe_binding(start, &root, &observation.runtime, &identity)
        .expect("PRE B is current");
    observation
        .pair
        .publish_claim(&root, &location.instance_dir, &written_b, true, &identity);
    let claim = crate::read_pair_claim(&root, host, &pre_b).expect("B claim");
    assert_eq!(claim.pair_claimed_at().to_bits(), 2.0f64.to_bits());

    drop(observation);
    let _ = fs::remove_dir_all(project_dir);
}

#[test]
fn failed_watch_write_after_worker_restart_keeps_the_selected_claim() {
    // v392g ①: a Watch write failure is not an explicit unpair, even with no local claim copy.
    let suffix = uuid::Uuid::new_v4();
    let project = format!("claim-watchfail-project-{suffix}");
    let post = format!("claim-watchfail-post-{suffix}");
    let pre_a = format!("claim-watchfail-pre-a-{suffix}");
    let kirin_root = PlatformPaths::current_kirin_tmp_root();
    let project_dir = kirin_root.join(&project);
    let _ = fs::remove_dir_all(&project_dir);
    let daw = format!("claim-watchfail-daw-{suffix}");
    let pair_pre_name = Arc::new(RwLock::new("PRE-A".to_string()));
    let pair_claimed_at = Arc::new(RwLock::new(1.0));
    let latched_pre = Arc::new(Mutex::new(Some(LatchedPre {
        name: "PRE-A".to_string(),
        instance_id: pre_a.clone(),
        project_dir: project_dir.clone(),
        pre_json: project_dir.join("unused-pre.json"),
        daw_session_id: Some(daw.clone()),
        host_process_id: Some(crate::current_host_process_id()),
        readiness: LatchedPreReadiness::Confirmed,
    })));
    let generation = Arc::new(AtomicU64::new(7));
    let owner = Arc::new(PairOwnershipLease::new());
    let worker = |start: Instant| {
        let read_generation = generation.clone();
        PostObservation::new(
            PostObservationRuntime {
                instance_id: Arc::new(RwLock::new(post.clone())),
                project_hash: Arc::new(RwLock::new(project.clone())),
                daw_session_id: Arc::new(RwLock::new(daw.clone())),
                record_sm: Arc::new(RecordStateMachine::new()),
                post_result: Arc::new(Mutex::new(crate::MeasureResult::default())),
                post_layout: crate::plugin_data::MeasurementLayout::new(
                    crate::channel_layout::ChannelLayout::stereo(),
                ),
                delta_result: Arc::new(Mutex::new(DeltaResult::default())),
                signal_state: Arc::new(crate::SignalStateWord::new(SignalState::Inactive)),
                is_playing: Arc::new(AtomicBool::new(false)),
                comparison_audition_active: Arc::new(AtomicBool::new(false)),
                watch_display: None,
            },
            PostPairObservationDeps {
                paired_pre_target: Arc::new(Mutex::new(Some(pre_a.clone()))),
                pair_pre_name: Arc::clone(&pair_pre_name),
                pair_binding_generation: Arc::new(move || read_generation.load(Ordering::Acquire)),
                release_pair_binding_if_current: Arc::new(|_: &str, _: u64| false),
                pair_claimed_at: Arc::clone(&pair_claimed_at),
                pair_release_notice: Arc::new(RwLock::new(None)),
                pair_owner: Arc::clone(&owner),
                latched_pre: Arc::clone(&latched_pre),
            },
            PostAnalysisEndpoints::new(None, None),
            start,
        )
    };
    let host = crate::current_host_process_id();
    let mut first = worker(Instant::now());
    let root = first.snapshot.kirin_root().to_path_buf();
    let identity = first.runtime.identity_snapshot();
    let location = first.snapshot.prepare(&identity);
    let written = first
        .pair
        .observe_binding(Instant::now(), &root, &first.runtime, &identity)
        .expect("PRE A is written to Watch");
    first
        .pair
        .publish_claim(&root, &location.instance_dir, &written, true, &identity);
    let claim = crate::read_pair_claim(&root, host, &pre_a).expect("A claim");
    drop(first);

    // The IO worker restarts with an empty local claim and its first Watch write fails.
    let mut second = worker(Instant::now());
    let location = second.snapshot.prepare(&identity);
    let written = second
        .pair
        .observe_binding(Instant::now(), &root, &second.runtime, &identity)
        .expect("PRE A is still selected");
    second
        .pair
        .publish_claim(&root, &location.instance_dir, &written, false, &identity);
    assert_eq!(
        crate::read_pair_claim(&root, host, &pre_a).as_ref(),
        Some(&claim)
    );
    assert!(crate::pair_claim_is_owned(&root, &claim), "A stays owned");

    // An explicit unpair still releases the claim after a successful Watch write.
    *latched_pre.lock().unwrap() = None;
    *pair_pre_name.write().unwrap() = String::new();
    generation.store(8, Ordering::Release);
    std::thread::sleep(Duration::from_millis(1100));
    let cleared = second
        .pair
        .observe_binding(Instant::now(), &root, &second.runtime, &identity)
        .expect("the empty selection is coherent");
    second
        .pair
        .publish_claim(&root, &location.instance_dir, &cleared, true, &identity);
    assert!(crate::read_pair_claim(&root, host, &pre_a).is_none());

    drop(second);
    drop(owner);
    let _ = fs::remove_dir_all(project_dir);
}

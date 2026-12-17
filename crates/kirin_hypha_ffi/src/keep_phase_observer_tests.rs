use super::*;
use crate::{channel_abi::ChannelLayout, KirinHyphaEngine, KIRIN_KEEP_PHASE_PREPARING};
use kirin_measure::capture_generation_tx::{
    __keep_fixture_ready_writer, __keep_fixture_writer_summary,
};
use kirin_measure::record_signal::{
    write_pending_claiming_expected_and_clock_for_generation, write_signal,
};
use kirin_measure::{
    mark_generation_terminal, read_active_generation, read_generation_terminal,
    read_preparing_generation, CaptureGenerationMember, CaptureGenerationTransaction,
    GenerationTerminalReason,
};
use std::cell::Cell;
use std::path::Path;
use std::sync::atomic::Ordering;
use std::sync::mpsc;
use std::thread;

fn staged(base: &Path) -> (CaptureGeneration, CaptureGenerationTransaction) {
    let generation = CaptureGeneration::new_for_members(
        "post-a".into(),
        "daw".into(),
        std::process::id(),
        ["a", "b", "c"]
            .into_iter()
            .map(|suffix| CaptureGenerationMember {
                project_hash: "project".into(),
                post_instance_id: format!("post-{suffix}"),
                pre_instance_id: format!("pre-{suffix}"),
                record_session_id: String::new(),
            })
            .collect(),
    );
    let mut transaction = CaptureGenerationTransaction::begin(base, &generation).unwrap();
    transaction.stage().unwrap();
    for member in &generation.members {
        let mut signal = write_pending_claiming_expected_and_clock_for_generation(
            base,
            &member.project_hash,
            &member.post_instance_id,
            member.pre_instance_id.clone(),
            generation.daw_session_id.clone(),
            None,
            &generation,
        )
        .unwrap();
        signal.status = SignalStatus::Acknowledged;
        write_signal(
            base,
            &member.project_hash,
            &member.post_instance_id,
            &signal,
        )
        .unwrap();
    }
    (generation, transaction)
}

fn observer(
    base: &Path,
    generation: &CaptureGeneration,
    member: &CaptureGenerationMember,
) -> KeepPhaseObserver {
    observer_with_phase(
        base,
        generation,
        member,
        Arc::new(KeepPhaseCell::new(KIRIN_KEEP_PHASE_PREPARING)),
    )
}

fn observer_with_phase(
    base: &Path,
    generation: &CaptureGeneration,
    member: &CaptureGenerationMember,
    phase: Arc<KeepPhaseCell>,
) -> KeepPhaseObserver {
    let operation = phase.begin_receiver().unwrap();
    KeepPhaseObserver {
        base: base.to_owned(),
        project: member.project_hash.clone(),
        post: member.post_instance_id.clone(),
        generation: generation.clone(),
        phase,
        operation,
    }
}

#[test]
fn exact_receivers_wait_through_eleven_seconds_of_progress_and_only_arm_on_publication() {
    use kirin_measure::plugin_data::Role;
    // Exercise both receiving POSTs through a full timeline, not just the already-active read.
    for (receiver, publish_at) in [(1, 11), (2, 15)] {
        let temp = tempfile::tempdir().unwrap();
        let base = temp.path();
        let (generation, mut transaction) = staged(base);
        let posts: Vec<_> = generation
            .members
            .iter()
            .map(|member| observer(base, &generation, member))
            .collect();
        let start = Instant::now();
        let elapsed = Cell::new(0_u64);
        let mut claims = Vec::new();
        let result = posts[receiver].observe(
            || start + Duration::from_secs(elapsed.get()),
            || {
                let seconds = elapsed.get() + 1;
                elapsed.set(seconds);
                if let Some(writer) = [2, 4, 6, 8, 10, 11].iter().position(|&at| at == seconds) {
                    claims.push(__keep_fixture_ready_writer(
                        base,
                        &generation,
                        &generation.members[writer / 2],
                        if writer % 2 == 0 {
                            Role::Pre
                        } else {
                            Role::Post
                        },
                    ));
                }
                assert!(read_active_generation(base).unwrap().is_none());
                assert!(
                    posts.iter().all(
                        |post| post.phase.load(Ordering::Acquire) == KIRIN_KEEP_PHASE_PREPARING
                    ),
                    "no POST may arm at t={seconds}s before exact publication"
                );
                if seconds == publish_at {
                    // All six claims really exist now. The real publisher owns promotion; the
                    // receiver must not itself grant ARMED based on six ready writers.
                    let evidence = __keep_fixture_writer_summary(base, &generation);
                    assert_eq!(evidence.len(), 6);
                    assert!(evidence.iter().all(|writer| writer["ready"] == true));
                    transaction
                        .commit_when_ready(kirin_measure::CAPTURE_PRODUCER_READY_TIMEOUT)
                        .unwrap();
                    assert!(read_preparing_generation(base).unwrap().is_none());
                }
            },
        );
        assert_eq!(result, CapturePublication::Active);
        assert_eq!(elapsed.get(), publish_at);
        assert_eq!(claims.len(), 6);
        assert_eq!(
            read_active_generation(base).unwrap().as_ref(),
            Some(&generation)
        );
        for (idx, post) in posts.iter().enumerate() {
            if idx != receiver {
                assert_eq!(
                    post.observe(
                        || start + Duration::from_secs(publish_at),
                        || panic!("already active")
                    ),
                    CapturePublication::Active
                );
            }
            assert_eq!(post.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_ARMED);
            assert_eq!(
                post.generation.capture_generation_id,
                generation.capture_generation_id
            );
        }

        // Retained active after Stop is not permission to arm a late receiver.
        mark_generation_terminal(base, &generation, GenerationTerminalReason::AllStop).unwrap();
        let retired = observer(base, &generation, &generation.members[receiver]);
        assert_eq!(
            retired.observe(|| start, || panic!("terminal")),
            CapturePublication::Ended
        );
        assert_eq!(retired.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_IDLE);
    }
}

#[test]
fn exact_receiving_post_retires_after_three_seconds_without_progress_or_terminal() {
    let temp = tempfile::tempdir().unwrap();
    let base = temp.path();
    let (generation, _transaction) = staged(base);
    let post = observer(base, &generation, &generation.members[1]);
    let start = Instant::now();
    let elapsed = Cell::new(0_u64);
    let result = post.observe(
        || start + Duration::from_secs(elapsed.get()),
        || {
            elapsed.set(elapsed.get() + 1);
            assert_eq!(
                post.phase.load(Ordering::Acquire),
                KIRIN_KEEP_PHASE_PREPARING
            );
        },
    );
    assert_eq!(elapsed.get(), 3);
    assert_eq!(result, CapturePublication::Stalled);
    assert_eq!(post.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_IDLE);
    assert!(read_active_generation(base).unwrap().is_none());
    assert_eq!(
        read_preparing_generation(base).unwrap().as_ref(),
        Some(&generation)
    );
    assert!(
        read_generation_terminal(
            base,
            &generation.capture_generation_id,
            generation.started_at_ms
        )
        .unwrap()
        .is_none(),
        "the receiver did not publish terminal, rollback, or a replacement"
    );
}

#[test]
fn keep_phase_returns_while_the_active_publisher_still_owns_the_lifecycle_lock() {
    use kirin_measure::plugin_data::Role;
    const THREAD_BOUND: Duration = Duration::from_secs(5);
    let temp = tempfile::tempdir().unwrap();
    let base = temp.path();
    let (generation, mut transaction) = staged(base);
    let claims: Vec<_> = generation
        .members
        .iter()
        .flat_map(|member| {
            [Role::Pre, Role::Post]
                .into_iter()
                .map(move |role| (member, role))
        })
        .map(|(member, role)| __keep_fixture_ready_writer(base, &generation, member, role))
        .collect();
    assert_eq!(claims.len(), 6);

    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    engine
        .keep_phase
        .store(KIRIN_KEEP_PHASE_PREPARING, Ordering::Release);
    let post = observer_with_phase(
        base,
        &generation,
        &generation.members[1],
        Arc::clone(&engine.keep_phase),
    );
    thread::scope(|scope| {
        let (active, active_rx) = mpsc::channel();
        let (release_publisher, publisher_release) = mpsc::channel();
        let publisher = scope.spawn(move || {
            transaction
                .__keep_fixture_commit_at_active(|| {
                    active.send(()).unwrap();
                    publisher_release.recv_timeout(THREAD_BOUND).unwrap();
                })
                .unwrap();
        });
        active_rx.recv_timeout(THREAD_BOUND).unwrap();

        let (busy, busy_rx) = mpsc::channel();
        let (resume_observer, observer_resume) = mpsc::channel();
        let monitored = scope.spawn(move || {
            let mut first = Some(busy);
            post.observe(Instant::now, || {
                if let Some(busy) = first.take() {
                    busy.send(()).unwrap();
                    observer_resume.recv_timeout(THREAD_BOUND).unwrap();
                }
            })
        });
        busy_rx
            .recv_timeout(THREAD_BOUND)
            .expect("observer encountered publisher lock");
        let (ui_phase, ui_phase_rx) = mpsc::channel();
        let engine_ref = &engine;
        scope.spawn(move || ui_phase.send(engine_ref.keep_phase()).unwrap());
        let before_release = ui_phase_rx.recv_timeout(THREAD_BOUND);
        release_publisher.send(()).unwrap();
        publisher.join().unwrap();
        resume_observer.send(()).unwrap();
        assert_eq!(before_release, Ok(KIRIN_KEEP_PHASE_PREPARING));
        assert_eq!(monitored.join().unwrap(), CapturePublication::Active);
        assert_eq!(engine.keep_phase(), KIRIN_KEEP_PHASE_ARMED);
    });
}

#[test]
fn unavailable_storage_retires_only_the_same_operation_even_after_the_path_returns() {
    let temp = tempfile::tempdir().unwrap();
    let base = temp.path().join("synthetic-store");
    let moved = temp.path().join("offline");
    let (generation, transaction) = staged(&base);
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    engine
        .keep_phase
        .store(KIRIN_KEEP_PHASE_PREPARING, Ordering::Release);
    let post = observer_with_phase(
        &base,
        &generation,
        &generation.members[1],
        Arc::clone(&engine.keep_phase),
    );
    std::fs::rename(&base, &moved).unwrap();
    assert_eq!(
        post.observe(Instant::now, || panic!("ended storage")),
        CapturePublication::Ended
    );
    assert_eq!(engine.keep_phase(), KIRIN_KEEP_PHASE_IDLE);
    std::fs::rename(&moved, &base).unwrap();
    assert_eq!(engine.keep_phase(), KIRIN_KEEP_PHASE_IDLE);

    // A stale observer cannot retire (or arm) a replacement from the same wall-clock tick.
    engine
        .keep_phase
        .store(KIRIN_KEEP_PHASE_PREPARING, Ordering::Release);
    let replacement = engine.keep_phase.begin_receiver().unwrap();
    assert_eq!(
        post.observe(Instant::now, || panic!("stale operation")),
        CapturePublication::Ended
    );
    assert!(engine.keep_phase.is_receiver_preparing(replacement));
    drop(transaction);
}

#[test]
fn fully_ready_receivers_retire_at_publication_deadline_and_reconcile_the_same_operation() {
    use kirin_measure::plugin_data::Role;
    let temporary = tempfile::tempdir().unwrap();
    let base = temporary.path();
    let (generation, mut transaction) = staged(base);
    let post = observer(base, &generation, &generation.members[1]);
    let start = Instant::now();
    let elapsed = Cell::new(0_u64);
    let claims: Vec<_> = generation
        .members
        .iter()
        .flat_map(|member| {
            [Role::Pre, Role::Post]
                .into_iter()
                .map(|role| __keep_fixture_ready_writer(base, &generation, member, role))
                .collect::<Vec<_>>()
        })
        .collect();
    let result = post.observe(
        || start + Duration::from_secs(elapsed.get()),
        || {
            elapsed.set(elapsed.get() + 1);
            assert_eq!(claims.len(), 6);
            if elapsed.get() == 11 {
                transaction
                    .commit_when_ready(kirin_measure::CAPTURE_PRODUCER_READY_TIMEOUT)
                    .unwrap();
            }
        },
    );
    assert_eq!(
        elapsed.get(),
        10,
        "ready writers cannot keep PREPARING forever without publication"
    );
    assert_eq!(post.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_IDLE);
    assert_eq!(result, CapturePublication::PublicationTimedOut);
    assert!(post.reconcile(), "pending publication is not an activation");
    transaction
        .commit_when_ready(kirin_measure::CAPTURE_PRODUCER_READY_TIMEOUT)
        .unwrap();
    assert!(
        !post.reconcile(),
        "a completed recheck no longer needs to poll"
    );
    assert_eq!(post.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_ARMED);
}

#[test]
fn first_project_can_reconcile_after_second_projects_late_broadcast() {
    use kirin_measure::plugin_data::Role;
    let temporary = tempfile::tempdir().unwrap();
    let base = temporary.path();
    let generation = CaptureGeneration::new_for_members(
        "post-a".into(),
        "daw".into(),
        std::process::id(),
        ["a", "b"]
            .into_iter()
            .map(|id| CaptureGenerationMember {
                project_hash: format!("project-{id}"),
                post_instance_id: format!("post-{id}"),
                pre_instance_id: format!("pre-{id}"),
                record_session_id: String::new(),
            })
            .collect(),
    );
    let mut transaction = CaptureGenerationTransaction::begin(base, &generation).unwrap();
    transaction.stage().unwrap();
    let prepare = |member: &CaptureGenerationMember| {
        kirin_measure::all_keep_signal::write_broadcast_for_generation(
            base,
            &member.project_hash,
            "post-a",
            generation.daw_session_id.clone(),
            generation.host_process_id,
            &generation,
        )
        .unwrap();
        let mut signal = write_pending_claiming_expected_and_clock_for_generation(
            base,
            &member.project_hash,
            &member.post_instance_id,
            member.pre_instance_id.clone(),
            generation.daw_session_id.clone(),
            None,
            &generation,
        )
        .unwrap();
        signal.status = SignalStatus::Acknowledged;
        write_signal(
            base,
            &member.project_hash,
            &member.post_instance_id,
            &signal,
        )
        .unwrap();
        [
            __keep_fixture_ready_writer(base, &generation, member, Role::Pre),
            __keep_fixture_ready_writer(base, &generation, member, Role::Post),
        ]
    };
    let _first_claims = prepare(&generation.members[0]);
    let first = observer(base, &generation, &generation.members[0]);
    let start = Instant::now();
    let elapsed = Cell::new(0_u64);
    let outcome = first.observe(
        || start + Duration::from_secs(elapsed.get()),
        || elapsed.set(elapsed.get() + 1),
    );
    assert_eq!(elapsed.get(), 3);
    assert_eq!(outcome, CapturePublication::Stalled);
    assert_eq!(first.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_IDLE);
    let _second_claims = prepare(&generation.members[1]);
    let second = observer(base, &generation, &generation.members[1]);
    transaction
        .commit_when_ready(kirin_measure::CAPTURE_PRODUCER_READY_TIMEOUT)
        .unwrap();
    assert_eq!(
        second.observe(|| start, || panic!("already active")),
        CapturePublication::Active
    );
    if KeepPhaseObserver::should_reconcile(outcome) {
        assert!(!first.reconcile(), "activation ends reconciliation");
    }
    assert_eq!(
        first.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_ARMED,
        "a first project stalled before the next broadcast must recover on the same successful operation",
    );
}

#[test]
fn late_reconciliation_exits_after_deadline_or_post_shutdown() {
    use kirin_measure::capture_contract::CAPTURE_PRODUCER_READY_LIMIT;
    for close_post in [false, true] {
        let temporary = tempfile::tempdir().unwrap();
        let base = temporary.path();
        let (generation, _transaction) = staged(base);
        let mut engine = Some(KirinHyphaEngine::new(48_000, ChannelLayout::stereo()));
        let phase = Arc::clone(&engine.as_ref().unwrap().keep_phase);
        phase.store(KIRIN_KEEP_PHASE_PREPARING, Ordering::Release);
        let post = observer_with_phase(base, &generation, &generation.members[1], phase);
        assert!(post
            .phase
            .finish_receiver(post.operation, KIRIN_KEEP_PHASE_IDLE));
        let start = Instant::now();
        let elapsed = Cell::new(Duration::ZERO);
        post.follow_late_publication(
            || start + elapsed.get(),
            || {
                elapsed.set(elapsed.get() + Duration::from_secs(1));
                if close_post || elapsed.get() > CAPTURE_PRODUCER_READY_LIMIT {
                    drop(engine.take());
                }
            },
        );
        assert_eq!(
            elapsed.get(),
            if close_post {
                Duration::from_secs(1)
            } else {
                CAPTURE_PRODUCER_READY_LIMIT
            },
            "the reconcile loop must quit when its own budget ends or the POST closes",
        );
        assert_eq!(
            read_preparing_generation(base).unwrap().as_ref(),
            Some(&generation)
        );
        assert_eq!(post.phase.load(Ordering::Acquire), KIRIN_KEEP_PHASE_IDLE);
    }
}

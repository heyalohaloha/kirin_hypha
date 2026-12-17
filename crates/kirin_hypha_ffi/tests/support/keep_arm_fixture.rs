use kirin_hypha_ffi::{KirinHyphaEngine, KIRIN_KEEP_PHASE_ARMED, KIRIN_KEEP_PHASE_IDLE};
use kirin_measure::{
    read_active_generation, read_generation_terminal, read_preparing_generation, read_signal,
    CaptureGeneration, SignalStatus,
};
use std::path::Path;
use std::sync::mpsc::{self, Receiver, RecvTimeoutError, TrySendError};
use std::thread;
use std::time::{Duration, Instant};

#[path = "keep_arm_fixture_diagnostics.rs"]
mod diagnostics;

const CALLBACK_PERIOD: Duration = Duration::from_millis(20);
const DRIVER_START_TIMEOUT: Duration = Duration::from_secs(8);
// Fixture deadlock guard only. A progressing Keep can legitimately take more than 10 s;
// the producer's existing 3 s no-progress deadline remains the readiness authority.
const FIXTURE_HANG_GUARD: Duration = Duration::from_secs(60);
const FAILURE_DIAGNOSTIC_WINDOW: Duration = Duration::from_secs(2);

/// A scoped worker is borrowed by this integration fixture and cannot safely be detached.
/// If any read, failure diagnostic, or scope join gets stuck, terminate only this synthetic
/// test binary with an explicit failure. The ordinary assertion path cancels the watchdog.
struct FixtureWatchdog(mpsc::Sender<()>);

impl FixtureWatchdog {
    fn start(deadline: Instant) -> Self {
        let (cancel, waiting) = mpsc::channel();
        thread::Builder::new()
            .name("hypha-synthetic-keep-hang".into())
            .spawn(move || {
                if waiting.recv_timeout(deadline.saturating_duration_since(Instant::now()))
                    == Err(RecvTimeoutError::Timeout)
                {
                    std::process::exit(124);
                }
            })
            .expect("fixture watchdog thread");
        Self(cancel)
    }
}

impl Drop for FixtureWatchdog {
    fn drop(&mut self) {
        let _ = self.0.send(());
    }
}

pub struct Pair<'a> {
    pre: &'a KirinHyphaEngine,
    post: &'a KirinHyphaEngine,
    project: &'static str,
    post_id: &'static str,
    pre_id: &'static str,
}

impl<'a> Pair<'a> {
    pub fn new(
        pre: &'a KirinHyphaEngine,
        post: &'a KirinHyphaEngine,
        project: &'static str,
        post_id: &'static str,
        pre_id: &'static str,
    ) -> Self {
        Self {
            pre,
            post,
            project,
            post_id,
            pre_id,
        }
    }

    fn is_armed(&self) -> bool {
        self.post.keep_phase() == KIRIN_KEEP_PHASE_ARMED && self.post.is_recording()
    }
}

/// Emulates a stopped host. During this scope only the driver calls push_samples. All locks,
/// receipt reads and assertions run elsewhere; the driver is joined before positioned audio
/// or stop checks can resume on the test thread.
pub fn arm(root: &Path, pairs: &[Pair<'_>], label: &str, press: impl FnOnce() -> bool) {
    assert!(!pairs.is_empty(), "{label}: test roster cannot be empty");
    let hard_deadline = Instant::now() + FIXTURE_HANG_GUARD;
    let _watchdog = FixtureWatchdog::start(hard_deadline);
    let deadline = hard_deadline - FAILURE_DIAGNOSTIC_WINDOW;
    let previous = read_active_generation(root).expect("read pre-action capture generation");
    assert!(
        read_preparing_generation(root)
            .expect("read pre-action preparation")
            .is_none(),
        "{label}: synthetic storage must not contain a retained preparation"
    );
    assert!(
        pairs.iter().all(|pair| {
            pair.post.keep_phase() == KIRIN_KEEP_PHASE_IDLE && !pair.post.is_recording()
        }),
        "{label}: every POST must be idle before the one accepted action"
    );

    thread::scope(|scope| {
        let (stop, stopped) = mpsc::channel::<()>();
        let (tick, ticks) = mpsc::sync_channel(1);
        scope.spawn(move || {
            let mut next = Instant::now();
            loop {
                for pair in pairs {
                    pair.pre.push_samples(&[], 2);
                }
                for pair in pairs {
                    pair.post.push_samples(&[], 2);
                }
                if matches!(tick.try_send(()), Err(TrySendError::Disconnected(()))) {
                    return;
                }
                // Follow the original time grid. Missed cycles are skipped, not burst replayed,
                // and a late callback never tacks a fresh 20 ms delay onto the schedule.
                let now = Instant::now();
                next += CALLBACK_PERIOD;
                while next <= now {
                    next += CALLBACK_PERIOD;
                }
                if !matches!(
                    stopped.recv_timeout(next.saturating_duration_since(now)),
                    Err(RecvTimeoutError::Timeout)
                ) {
                    return;
                }
            }
        });

        ticks
            .recv_timeout(DRIVER_START_TIMEOUT)
            .expect("synthetic callback driver must run before pressing Keep");
        assert!(press(), "{label}: Keep must be accepted");
        // Bind once immediately after the only accepted action. A later active roster cannot
        // substitute for this attempt. If publication already won, the same active is visible.
        let generation = accepted_generation(root, pairs, previous.as_ref());
        let (ready, result) = mpsc::sync_channel(1);
        let observed = generation.clone();
        scope.spawn(move || {
            // Coalesced driver ticks wake the monitor, not the test's control thread.
            let outcome =
                observed.and_then(|generation| observe(root, pairs, &generation, &ticks, deadline));
            let _ = ready.send(outcome);
        });

        let outcome = result.recv_timeout(deadline.saturating_duration_since(Instant::now()));
        if !matches!(&outcome, Ok(Ok(()))) {
            report_publication(root, pairs, generation.as_ref().ok());
            panic!(
                "{label}: accepted Keep did not arm the exact generation: {outcome:?}; \
                 POST={:?}; PRE={:?}",
                pairs
                    .iter()
                    .map(|pair| (
                        pair.post_id,
                        pair.post.keep_phase(),
                        pair.post.is_recording(),
                        pair.post.paired_pre_target_snapshot(),
                        pair.post.drain_keep_action_notice(),
                        pair.post.record_error_message(),
                        pair.post.__keep_arm_diagnostics_for_test(),
                    ))
                    .collect::<Vec<_>>(),
                pairs
                    .iter()
                    .map(|pair| (
                        pair.pre_id,
                        pair.pre.record_acknowledged(),
                        pair.pre.is_recording(),
                        pair.pre.__keep_arm_diagnostics_for_test(),
                    ))
                    .collect::<Vec<_>>(),
            );
        }
        let generation = generation.expect("success is tied to the pressed generation");
        assert!(
            publication(root, &generation) == Ok(Publication::Active)
                && pairs.iter().all(Pair::is_armed),
            "{label}: the exact generation must still be active with every POST ARMED and recording"
        );
        drop(stop);
    });
}

fn accepted_generation(
    root: &Path,
    pairs: &[Pair<'_>],
    previous: Option<&CaptureGeneration>,
) -> Result<CaptureGeneration, String> {
    let generation = match read_preparing_generation(root).map_err(|error| error.to_string())? {
        Some(generation) => generation,
        None => read_active_generation(root)
            .map_err(|error| error.to_string())?
            .ok_or("the accepted action has no preparing or active receipt")?,
    };
    if previous.is_some_and(|old| old.capture_generation_id == generation.capture_generation_id)
        || generation.originator_post_instance_id != pairs[0].post_id
        || generation.host_process_id != std::process::id()
        || generation.members.len() != pairs.len()
        || !pairs.iter().all(|pair| {
            generation
                .member(pair.project, pair.post_id)
                .is_some_and(|member| member.pre_instance_id == pair.pre_id)
        })
    {
        return Err("the accepted action did not publish a new exact roster".into());
    }
    Ok(generation)
}

fn observe(
    root: &Path,
    pairs: &[Pair<'_>],
    generation: &CaptureGeneration,
    ticks: &Receiver<()>,
    deadline: Instant,
) -> Result<(), String> {
    let origin = &pairs[0];
    loop {
        ticks
            .recv_timeout(deadline.saturating_duration_since(Instant::now()))
            .map_err(|error| format!("fixture callback/monitor hang guard: {error}"))?;
        if Instant::now() >= deadline {
            return Err("fixture hang guard elapsed without a terminal result".into());
        }
        if origin.post.keep_phase() == KIRIN_KEEP_PHASE_IDLE {
            return Err(format!(
                "initiating POST left preparation: action={:?}, io={:?}",
                origin.post.drain_keep_action_notice(),
                origin.post.record_error_message()
            ));
        }
        if publication(root, generation)? == Publication::Preparing {
            continue;
        }
        if !pairs.iter().all(Pair::is_armed) {
            // A committed roster already contains every actual writer. IDLE + still recording
            // here is the existing receiver-observer retirement, not a slow callback warm-up.
            if let Some(retired) = pairs.iter().find(|pair| {
                pair.post.keep_phase() == KIRIN_KEEP_PHASE_IDLE && pair.post.is_recording()
            }) {
                return Err(format!(
                    "exact generation active but recording POST {} has retired its observer",
                    retired.post_id
                ));
            }
            continue;
        }
        for pair in pairs {
            let member = generation
                .member(pair.project, pair.post_id)
                .ok_or_else(|| format!("active roster missing {}", pair.post_id))?;
            let exact = member.pre_instance_id == pair.pre_id
                && read_signal(root, pair.project, pair.post_id).is_some_and(|signal| {
                    signal.status == SignalStatus::Acknowledged
                        && signal.requested_by == pair.post_id
                        && signal.target_pre_instance_id == pair.pre_id
                        && signal.capture_generation_id == generation.capture_generation_id
                        && signal.generation_started_at_ms == generation.started_at_ms
                        && signal.session_id == member.record_session_id
                });
            if !exact {
                return Err(format!(
                    "no exact acknowledged session for {}",
                    pair.post_id
                ));
            }
        }
        return Ok(());
    }
}

#[derive(Debug, PartialEq, Eq)]
enum Publication {
    Preparing,
    Active,
}

fn publication(root: &Path, generation: &CaptureGeneration) -> Result<Publication, String> {
    let check_terminal = || match read_generation_terminal(
        root,
        &generation.capture_generation_id,
        generation.started_at_ms,
    ) {
        Ok(None) => Ok(()),
        Ok(Some(marker)) => Err(format!(
            "the pressed generation is terminal: {:?}",
            marker.terminal_reason
        )),
        Err(error) => Err(format!(
            "cannot read the pressed generation's terminal marker: {error}"
        )),
    };
    check_terminal()?;
    let preparing = read_preparing_generation(root).map_err(|error| error.to_string())?;
    if preparing
        .as_ref()
        .is_some_and(|current| current != generation)
    {
        return Err("the pressed generation was replaced by another preparation".into());
    }
    // Publication writes active before retiring preparing, so read in that order. Another
    // active pointer is never accepted in place of the receipt captured at the one press.
    let active = read_active_generation(root).map_err(|error| error.to_string())?;
    check_terminal()?;
    if active.as_ref() == Some(generation) {
        Ok(Publication::Active)
    } else if preparing.as_ref() == Some(generation) {
        Ok(Publication::Preparing)
    } else {
        Err("the pressed generation owns neither preparing nor active".into())
    }
}

fn report_publication(root: &Path, pairs: &[Pair<'_>], generation: Option<&CaptureGeneration>) {
    let identity =
        |current: CaptureGeneration| (current.capture_generation_id, current.started_at_ms);
    let preparing = read_preparing_generation(root).map(|current| current.map(identity));
    let active = read_active_generation(root).map(|current| current.map(identity));
    let terminal = generation.map(|generation| {
        read_generation_terminal(
            root,
            &generation.capture_generation_id,
            generation.started_at_ms,
        )
        .map(|marker| marker.map(|marker| marker.terminal_reason))
    });
    let writers = generation.map(|generation| diagnostics::writer_summary(root, generation));
    eprintln!(
        "Keep publication at fixture failure: preparing={preparing:?} active={active:?} terminal={terminal:?} writers={writers:?}"
    );
    eprintln!(
        "Keep POST phases at fixture failure: {:?}",
        pairs
            .iter()
            .map(|pair| (
                pair.post_id,
                pair.post.keep_phase(),
                pair.post.is_recording()
            ))
            .collect::<Vec<_>>()
    );
}

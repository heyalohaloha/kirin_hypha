//! Non-RT receiver observation of the exact publisher's existing durable progress.
use super::*;
use crate::capture_contract::{CAPTURE_PRODUCER_READY_LIMIT, CAPTURE_PRODUCER_READY_TIMEOUT};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CapturePublication {
    Active,
    Ended,
    Stalled,
    PublicationTimedOut,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum PublicationState {
    Active,
    Preparing,
    Ended,
}

fn publication_state(base: &Path, expected: &CaptureGeneration) -> PublicationState {
    let not_terminal = || {
        matches!(
            crate::read_generation_terminal(
                base,
                &expected.capture_generation_id,
                expected.started_at_ms
            ),
            Ok(None)
        )
    };
    if !not_terminal() {
        return PublicationState::Ended;
    }
    let Ok(preparing) = read_preparing_generation(base) else {
        return PublicationState::Ended;
    };
    if preparing
        .as_ref()
        .is_some_and(|current| current != expected)
    {
        return PublicationState::Ended;
    }
    // The publisher writes active before removing preparing. Read active second even when
    // preparing disappeared, but never accept a retained active from a different generation.
    let Ok(active) = read_active_generation(base) else {
        return PublicationState::Ended;
    };
    if !not_terminal() {
        PublicationState::Ended
    } else if active.as_ref() == Some(expected) {
        PublicationState::Active
    } else if preparing.as_ref() == Some(expected) {
        PublicationState::Preparing
    } else {
        PublicationState::Ended
    }
}

#[derive(Clone, Copy)]
enum ReadinessResult {
    Resolved(CapturePublication),
    AllWritersReady,
}

fn all_writers_ready(base: &Path, expected: &CaptureGeneration) -> bool {
    !expected.members.is_empty() && ready::generation_producers_ready(base, expected)
}

/// Follow only the exact preparing generation. The initial stage uses the publisher's actual
/// progress and deadlines. The publisher stops its preparation clock once all writers are ready;
/// it may still need to sync the archive and publish active. In that second stage, continuation
/// requires the same operation, same preparing roster and all existing ready claims. Neither
/// stage can authorize ARMED without durable active.
pub fn wait_for_capture_publication(
    base: &Path,
    expected: &CaptureGeneration,
    mut still_current: impl FnMut() -> bool,
    mut now: impl FnMut() -> Instant,
    mut pause: impl FnMut(),
) -> CapturePublication {
    use CapturePublication::{Active, Ended, Stalled};
    let mut finished = None;
    let mut producer_progress = ready::ProducerProgress::default();
    let _ = wait_for_producers_report(
        CAPTURE_PRODUCER_READY_TIMEOUT,
        || {
            let state = if still_current() {
                publication_state(base, expected)
            } else {
                PublicationState::Ended
            };
            match state {
                PublicationState::Preparing => {
                    let (ready, progress) = producer_progress.observe(base, expected);
                    if ready == expected.members.len() * 2 && ready != 0 {
                        finished = Some(ReadinessResult::AllWritersReady);
                        (1, 0)
                    } else {
                        (0, ready.max(progress))
                    }
                }
                PublicationState::Active => {
                    finished = Some(ReadinessResult::Resolved(Active));
                    (1, 0)
                }
                PublicationState::Ended => {
                    finished = Some(ReadinessResult::Resolved(Ended));
                    (1, 0)
                }
            }
        },
        1,
        &mut now,
        &mut pause,
    );
    match finished {
        Some(ReadinessResult::Resolved(outcome)) => return outcome,
        Some(ReadinessResult::AllWritersReady) => {}
        None => {
            // Resolve publication/all-ready once again before declaring a simultaneous stall.
            if !still_current() {
                return Ended;
            }
            match publication_state(base, expected) {
                PublicationState::Active => return Active,
                PublicationState::Ended => return Ended,
                PublicationState::Preparing if !all_writers_ready(base, expected) => {
                    return Stalled
                }
                PublicationState::Preparing => {}
            }
        }
    }
    let publication_deadline = now() + CAPTURE_PRODUCER_READY_LIMIT;
    loop {
        if !still_current() {
            return Ended;
        }
        match publication_state(base, expected) {
            PublicationState::Active => return Active,
            PublicationState::Ended => return Ended,
            PublicationState::Preparing if !all_writers_ready(base, expected) => {
                // A legitimate active may have replaced preparing during the claims read.
                return if publication_state(base, expected) == PublicationState::Active {
                    Active
                } else {
                    Ended
                };
            }
            PublicationState::Preparing => {
                if now() >= publication_deadline {
                    return CapturePublication::PublicationTimedOut;
                }
                pause();
            }
        }
    }
}

/// A low-frequency control-side reconciliation must leave replaced or terminal operations alone.
pub fn capture_publication_still_pending(base: &Path, expected: &CaptureGeneration) -> bool {
    publication_state(base, expected) != PublicationState::Ended
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CaptureActivation {
    Applied,
    Retry,
    Ended,
}

/// Use only the existing lifecycle lock, never wait for it and never take keep_control in
/// `apply`. Under shared access, terminal publication and the caller's atomic operation-checked
/// phase transition have an unambiguous order. No storage is created or changed.
pub fn try_activate_capture_publication(
    base: &Path,
    expected: &CaptureGeneration,
    apply: impl FnOnce() -> bool,
) -> CaptureActivation {
    use CaptureActivation::{Applied, Ended, Retry};
    if publication_state(base, expected) != PublicationState::Active {
        return Ended;
    }
    match crate::capture_generation_lifecycle::try_with_existing_generation_lifecycle(
        base,
        &expected.capture_generation_id,
        || publication_state(base, expected) == PublicationState::Active && apply(),
    ) {
        Ok(Some(true)) => Applied,
        // No timeout restart and no new owner inference: require the same existing positive
        // writer claims while the publisher/terminal lock is momentarily busy.
        Ok(None) if all_writers_ready(base, expected) => Retry,
        _ => Ended,
    }
}

#[cfg(feature = "test-support")]
impl CaptureGenerationTransaction {
    #[doc(hidden)]
    pub fn __keep_fixture_timeout_one_writer(&mut self) -> Result<(), CaptureGenerationError> {
        let mut claims = Vec::new();
        for (index, member) in self.generation.members.iter().enumerate() {
            let mut signal = crate::read_signal(
                &self.base_dir,
                &member.project_hash,
                &member.post_instance_id,
            )
            .expect("production Keep staged a request");
            signal.status = crate::record_signal::SignalStatus::Acknowledged;
            crate::record_signal::write_signal(
                &self.base_dir,
                &member.project_hash,
                &member.post_instance_id,
                &signal,
            )
            .expect("fixture acknowledges existing request");
            claims.push(__keep_fixture_ready_writer(
                &self.base_dir,
                &self.generation,
                member,
                crate::plugin_data::Role::Pre,
            ));
            if index != 0 {
                claims.push(__keep_fixture_ready_writer(
                    &self.base_dir,
                    &self.generation,
                    member,
                    crate::plugin_data::Role::Post,
                ));
            }
        }
        let clock = std::cell::Cell::new(Instant::now());
        let timeout = Duration::from_secs(10);
        self.commit_when_ready_observing(
            timeout,
            || clock.get(),
            || clock.set(clock.get() + timeout),
        )
    }

    #[doc(hidden)]
    pub fn __keep_fixture_commit_at_active(
        &mut self,
        at_active: impl FnOnce(),
    ) -> Result<(), CaptureGenerationError> {
        self.commit_observing_active(at_active)
    }
}

#[cfg(feature = "test-support")]
#[doc(hidden)]
pub fn __keep_fixture_ready_writer(
    base: &Path,
    generation: &CaptureGeneration,
    member: &crate::CaptureGenerationMember,
    role: Role,
) -> impl Sized {
    let instance = match role {
        Role::Pre => &member.pre_instance_id,
        Role::Post => &member.post_instance_id,
    };
    let mut claim = crate::record_writer_claim::claim_writer_for_generation(
        base,
        &member.project_hash,
        &member.record_session_id,
        role,
        instance,
        &generation.capture_generation_id,
        generation.started_at_ms,
    )
    .expect("synthetic exact writer claim");
    claim.mark_ready().expect("synthetic writer ready");
    claim
}

//! The producer barrier of a capture generation: which PRE/POST writers are ready, and the
//! observable progress of a slow host before they are.

use super::*;

/// The producer barrier: true once every one of `total` producers is ready. `observe` returns the
/// ready producers and the progress made so far (ready producers plus earlier observable steps,
/// such as a PRE that acknowledged the Record and is opening its writer). Ends after `timeout`
/// without progress. Each new milestone also renews the safety window, so its initial deadline
/// never rejects a roster that is still progressing.
#[cfg(test)]
pub(super) fn wait_for_producers(
    timeout: Duration,
    observe: impl FnMut() -> (usize, usize),
    total: usize,
    now: impl FnMut() -> Instant,
    pause: impl FnMut(),
) -> bool {
    wait_for_producers_report(timeout, observe, total, now, pause).ready
}

#[derive(Debug, Default, serde::Serialize)]
pub(super) struct ProducerWaitReport {
    pub ready: bool,
    pub ready_count: usize,
    pub last_progress: usize,
    pub best_progress: usize,
    pub total: usize,
    pub polls: u64,
    pub elapsed_ms: Option<u128>,
    pub since_progress_ms: Option<u128>,
    pub no_progress_timeout_ms: u128,
    pub safety_window_ms: u128,
    pub no_progress_expired: bool,
    pub safety_window_expired: bool,
}

/// Same barrier decisions and clock reads; the extra fields describe only the observation that
/// ended the wait. A long scheduling gap can cross both deadlines, so both flags are retained.
pub(super) fn wait_for_producers_report(
    timeout: Duration,
    mut observe: impl FnMut() -> (usize, usize),
    total: usize,
    mut now: impl FnMut() -> Instant,
    mut pause: impl FnMut(),
) -> ProducerWaitReport {
    let started = now();
    let safety_window = timeout.max(crate::capture_contract::CAPTURE_PRODUCER_READY_LIMIT);
    let mut limit = started + safety_window;
    let mut no_progress_deadline = started + timeout;
    let mut best = 0;
    let mut last_progress_at = started;
    let mut polls = 0;
    loop {
        let (count, progress) = observe();
        polls += 1;
        if total > 0 && count >= total {
            return ProducerWaitReport {
                ready: true,
                ready_count: count,
                total,
                polls,
                ..Default::default()
            };
        }
        let at = now();
        let progress = progress.max(count);
        if progress > best {
            best = progress;
            last_progress_at = at;
            no_progress_deadline = at + timeout;
            limit = at + safety_window;
        }
        if at >= no_progress_deadline || at >= limit {
            return ProducerWaitReport {
                ready: false,
                ready_count: count,
                last_progress: progress,
                best_progress: best,
                total,
                polls,
                elapsed_ms: Some(at.saturating_duration_since(started).as_millis()),
                since_progress_ms: Some(at.saturating_duration_since(last_progress_at).as_millis()),
                no_progress_timeout_ms: timeout.as_millis(),
                safety_window_ms: safety_window.as_millis(),
                no_progress_expired: at >= no_progress_deadline,
                safety_window_expired: at >= limit,
            };
        }
        pause();
    }
}

/// Steps each roster member's PRE has taken into this exact generation before its writer is ready:
/// it took the Record entry claim, then acknowledged (its Record and Measure are up and its writer
/// is being opened). Progress only; never readiness.
pub(super) fn acknowledged_member_count(base_dir: &Path, generation: &CaptureGeneration) -> usize {
    generation
        .members
        .iter()
        .map(|member| {
            let entered = crate::record_entry_lock::record_entry_claimed(
                base_dir,
                &member.project_hash,
                &member.record_session_id,
                Role::Pre,
                &member.pre_instance_id,
            );
            let acknowledged =
                read_signal(base_dir, &member.project_hash, &member.post_instance_id).is_some_and(
                    |signal| {
                        signal.status == crate::record_signal::SignalStatus::Acknowledged
                            && signal.capture_generation_id == generation.capture_generation_id
                            && signal.generation_started_at_ms == generation.started_at_ms
                            && signal.session_id == member.record_session_id
                    },
                );
            usize::from(entered) + usize::from(acknowledged)
        })
        .sum()
}

pub(super) fn generation_producers_ready(base_dir: &Path, generation: &CaptureGeneration) -> bool {
    !generation.members.is_empty()
        && ready_producer_count(base_dir, generation) == generation.members.len() * 2
}

/// One observer per wait on one immutable capture roster. Sample progress can briefly disappear
/// when a claim is being replaced or read fails. Keep one high-water mark per exact lane so
/// that a different writer's real advance is not hidden by that temporary absence.
#[derive(Default)]
pub(super) struct ProducerProgress {
    sample_high_water: Vec<usize>,
}

impl ProducerProgress {
    fn retain_samples(&mut self, lane: usize, observed: usize) -> usize {
        if self.sample_high_water.len() <= lane {
            self.sample_high_water.resize(lane + 1, 0);
        }
        let high = &mut self.sample_high_water[lane];
        *high = (*high).max(observed);
        *high
    }

    pub(super) fn observe(
        &mut self,
        base: &Path,
        generation: &CaptureGeneration,
    ) -> (usize, usize) {
        let ready = ready_producer_count(base, generation);
        if ready != 0 && ready == generation.members.len() * 2 {
            // Both callers consume readiness before progress. Once every exact
            // writer is ready, skip the additional preparation-only file reads.
            return (ready, ready);
        }
        // Only this generation's samples count. Readiness still comes from fresh claims,
        // never from a high-water mark.
        let samples =
            generation
                .members
                .iter()
                .enumerate()
                .fold(0_usize, |total, (index, member)| {
                    [Role::Pre, Role::Post].into_iter().enumerate().fold(
                        total,
                        |total, (side, role)| {
                            let observed = crate::record_entry_lock::measure_preparation_samples(
                                base, generation, member, role,
                            );
                            total.saturating_add(self.retain_samples(index * 2 + side, observed))
                        },
                    )
                });
        (
            ready,
            ready
                .saturating_add(acknowledged_member_count(base, generation))
                .saturating_add(claimed_writer_count(base, generation))
                .saturating_add(samples),
        )
    }
}

/// PRE and POST writers of the roster that own their exact Record session and are ready.
pub(super) fn ready_producer_count(base_dir: &Path, generation: &CaptureGeneration) -> usize {
    count_writers(
        base_dir,
        generation,
        crate::record_writer_claim::writer_claim_ready_for_generation,
    )
}

/// Writers of the roster that took their exact claim, ready or still creating their artifacts. On
/// a slow disk each durable write of a new writer takes hundreds of milliseconds, so the claim is
/// one observable step of its own. Progress only; never readiness.
fn claimed_writer_count(base_dir: &Path, generation: &CaptureGeneration) -> usize {
    count_writers(
        base_dir,
        generation,
        crate::record_writer_claim::writer_claim_execution_active_for_generation,
    )
}

type WriterCheck = fn(
    &Path,
    &str,
    &str,
    Role,
    &str,
    &str,
    i64,
    u32,
) -> Result<bool, crate::record_writer_claim::WriterClaimError>;

fn count_writers(base_dir: &Path, generation: &CaptureGeneration, check: WriterCheck) -> usize {
    if !process_is_alive(generation.host_process_id) {
        return 0;
    }
    let holds = |member: &crate::capture_generation::CaptureGenerationMember,
                 role: Role,
                 instance_id: &str| {
        !instance_id.trim().is_empty()
            && check(
                base_dir,
                &member.project_hash,
                &member.record_session_id,
                role,
                instance_id,
                &generation.capture_generation_id,
                generation.started_at_ms,
                generation.host_process_id,
            )
            .unwrap_or(false)
    };
    generation
        .members
        .iter()
        .map(|member| {
            usize::from(holds(member, Role::Pre, &member.pre_instance_id))
                + usize::from(holds(member, Role::Post, &member.post_instance_id))
        })
        .sum()
}

#[cfg(test)]
mod progress_tests {
    use super::*;

    #[test]
    fn a_missing_writer_sample_count_cannot_mask_another_writers_advance() {
        let mut progress = ProducerProgress::default();
        assert_eq!(
            progress.retain_samples(0, 20) + progress.retain_samples(1, 5),
            25
        );
        assert_eq!(
            progress.retain_samples(0, 0) + progress.retain_samples(1, 8),
            28
        );
        assert_eq!(
            progress.retain_samples(0, 20) + progress.retain_samples(1, 8),
            28
        );
    }
}

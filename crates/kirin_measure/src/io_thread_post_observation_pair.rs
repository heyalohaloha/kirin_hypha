//! Exact pair lifecycle owned by the ordered POST observation cycle.

use std::path::Path;
use std::sync::{Arc, Mutex, RwLock};
use std::time::Instant;

use crate::pairing_scope::LatchedPre;
use crate::{PairClaim, PairOwnershipLease};

use crate::io_thread_post::pair_claim::service_pair_claim;
use crate::io_thread_post::reservation::ReservationLeaseRefresh;
use crate::io_thread_post::self_check::PairSelfCheckState;
use crate::io_thread_post::tick::WatchLatch;
use crate::io_thread_post::{PairBindingGenerationFn, ReleasePairBindingIfCurrentFn};

use super::runtime::{PostObservationIdentity, PostObservationRuntime};

pub(in crate::io_thread_post) struct PostPairObservationDeps {
    pub(in crate::io_thread_post) paired_pre_target: Arc<Mutex<Option<String>>>,
    pub(in crate::io_thread_post) pair_pre_name: Arc<RwLock<String>>,
    pub(in crate::io_thread_post) pair_binding_generation: PairBindingGenerationFn,
    pub(in crate::io_thread_post) release_pair_binding_if_current: ReleasePairBindingIfCurrentFn,
    pub(in crate::io_thread_post) pair_claimed_at: Arc<RwLock<f64>>,
    pub(in crate::io_thread_post) pair_release_notice: Arc<RwLock<Option<String>>>,
    pub(in crate::io_thread_post) pair_owner: Arc<PairOwnershipLease>,
    pub(in crate::io_thread_post) latched_pre: Arc<Mutex<Option<LatchedPre>>>,
}

/// Selector name, latch and claim-time guards held from the last check until the claim is
/// published, so a restore cannot change any field of the checked tuple before publication.
type SelectorGuards<'a> = (
    std::sync::RwLockReadGuard<'a, String>,
    std::sync::MutexGuard<'a, Option<LatchedPre>>,
    std::sync::RwLockReadGuard<'a, f64>,
);

#[derive(PartialEq)]
pub(super) struct PostPairSnapshot {
    pub(super) name: String,
    pub(super) claimed_at: f64,
    pub(super) binding_generation: u64,
    pub(super) pre_instance_id: Option<String>,
    pre_project: Option<String>,
}

pub(super) struct PostPairObservation {
    deps: PostPairObservationDeps,
    self_check: PairSelfCheckState,
    reservation: ReservationLeaseRefresh,
    owned_claim: Option<PairClaim>,
    next_claim_publish: Instant,
}

impl PostPairObservation {
    pub(super) fn new(deps: PostPairObservationDeps, now: Instant) -> Self {
        Self {
            deps,
            self_check: PairSelfCheckState::new(now),
            reservation: ReservationLeaseRefresh::new(now),
            owned_claim: None,
            next_claim_publish: now,
        }
    }

    pub(super) fn refresh_reservation(
        &mut self,
        cycle_now: Instant,
        runtime: &PostObservationRuntime,
        identity: &PostObservationIdentity,
    ) {
        self.reservation.service(
            cycle_now,
            runtime.record_sm.is_recording(),
            &self.deps.paired_pre_target,
            &identity.project_hash,
            &identity.instance_id,
        );
    }

    pub(super) fn observe_binding(
        &mut self,
        cycle_now: Instant,
        kirin_root: &Path,
        runtime: &PostObservationRuntime,
        identity: &PostObservationIdentity,
    ) -> Option<PostPairSnapshot> {
        self.resume_predecessor_presentation();
        let deps = &self.deps;
        let reset_if_current = |expected, apply: &mut dyn FnMut()| {
            let Ok(name) = deps.pair_pre_name.try_read() else {
                return false;
            };
            let Ok(slot) = deps.latched_pre.try_lock() else {
                return false;
            };
            if !name.is_empty() || slot.is_some() || (deps.pair_binding_generation)() != expected {
                return false;
            }
            apply();
            true
        };
        // Retry before trying the observation: even an empty pair or a busy claim clock does
        // not discard the local cleanup continuation for the released generation.
        self.self_check.retry_presentation(
            (deps.pair_binding_generation)(),
            &deps.pair_claimed_at,
            &deps.pair_release_notice,
            &runtime.delta_result,
            &reset_if_current,
        );
        if let Some(sample) = Self::read_snapshot(deps) {
            self.self_check.service(
                cycle_now,
                kirin_root,
                &runtime.record_sm,
                &runtime.is_playing,
                &runtime.signal_state,
                sample.pre_instance_id.as_deref(),
                &sample.name,
                sample.binding_generation,
                &identity.project_hash,
                &identity.instance_id,
                deps.pair_owner.owner_id(),
                sample.claimed_at,
                &deps.release_pair_binding_if_current,
                &deps.pair_claimed_at,
                &deps.pair_release_notice,
                &runtime.delta_result,
                reset_if_current,
            );
        } else {
            self.self_check.discard_observation();
        }
        Self::read_snapshot(deps)
    }

    pub(super) fn current_for_watch(&self) -> Option<PostPairSnapshot> {
        Self::read_snapshot(&self.deps)
    }

    fn read_snapshot(deps: &PostPairObservationDeps) -> Option<PostPairSnapshot> {
        Self::read_snapshot_holding(deps).map(|(snapshot, _selector)| snapshot)
    }

    /// Read the coherent tuple and keep the selector guards it was read under.
    fn read_snapshot_holding(
        deps: &PostPairObservationDeps,
    ) -> Option<(PostPairSnapshot, SelectorGuards<'_>)> {
        let name = deps.pair_pre_name.try_read().ok()?;
        let slot = deps.latched_pre.try_lock().ok()?;
        let before = (deps.pair_binding_generation)();
        let clock = hold_local_claim_timestamp(&deps.pair_claimed_at)?;
        let claimed_at = *clock;
        let snapshot = (before == (deps.pair_binding_generation)()).then(|| PostPairSnapshot {
            name: name.clone(),
            claimed_at: if name.is_empty() && slot.is_none() {
                0.0
            } else {
                claimed_at
            },
            binding_generation: before,
            pre_instance_id: slot.as_ref().map(|pre| pre.instance_id.clone()),
            pre_project: slot
                .as_ref()
                .and_then(|pre| pre.project_dir.file_name()?.to_str().map(str::to_owned)),
        })?;
        Some((snapshot, (name, slot, clock)))
    }

    /// The same coherent tuple is required for optional analysis after Watch I/O.
    pub(super) fn binding_is_current(&self, snapshot: &PostPairSnapshot) -> bool {
        Self::read_snapshot(&self.deps).as_ref() == Some(snapshot)
    }

    /// Publish only the tuple Watch I/O wrote; a reselection invalidates it before commit.
    pub(super) fn publish_claim(
        &mut self,
        kirin_root: &Path,
        instance_dir: &Path,
        written: &PostPairSnapshot,
        snapshot_written: bool,
        identity: &PostObservationIdentity,
    ) {
        let deps = &self.deps;
        service_pair_claim(
            kirin_root,
            instance_dir,
            snapshot_written,
            written.pre_instance_id.as_deref(),
            &identity.project_hash,
            &identity.instance_id,
            written.claimed_at,
            &deps.pair_owner,
            &mut self.owned_claim,
            &mut self.next_claim_publish,
            |expected_pre, expected_claimed_at| {
                // The proposal must be the written tuple itself (an empty proposal for a selected
                // PRE is rejected), and the selector stays locked until the claim is published.
                let (current, selector) = Self::read_snapshot_holding(deps)?;
                let proposal_matches = expected_pre == written.pre_instance_id.as_deref()
                    && (expected_pre.is_none()
                        || expected_claimed_at.to_bits() == written.claimed_at.to_bits());
                (current == *written && proposal_matches).then_some(selector)
            },
        );
    }

    pub(super) fn watch_latch<'a>(&'a self, snapshot: &'a PostPairSnapshot) -> WatchLatch<'a> {
        WatchLatch::new(
            &self.deps.latched_pre,
            &self.deps.pair_pre_name,
            &self.deps.pair_binding_generation,
            snapshot.binding_generation,
            &snapshot.name,
            snapshot.pre_instance_id.as_deref(),
        )
        .with_observation_metadata(
            snapshot.pre_project.as_deref(),
            &self.deps.pair_claimed_at,
            snapshot.claimed_at,
        )
    }

    pub(super) fn name_for_record_lifecycle(&self) -> String {
        crate::io_thread_post::identity::snapshot_pair_pre_name(&self.deps.pair_pre_name)
    }

    fn resume_predecessor_presentation(&mut self) {
        let handed = self.deps.pair_owner.take_pending_presentation();
        self.self_check.adopt_pending(handed);
    }

    pub(super) fn latched_pre(&self) -> &Arc<Mutex<Option<LatchedPre>>> {
        &self.deps.latched_pre
    }

    pub(super) fn owner_id(&self) -> &str {
        self.deps.pair_owner.owner_id()
    }
}

impl Drop for PostPairObservation {
    fn drop(&mut self) {
        // v392f ④: an IO restart must not lose a release notice that was still busy.
        if let Some(pending) = self.self_check.take_pending() {
            self.deps.pair_owner.stash_pending_presentation(pending);
        }
    }
}

/// The selector is already held at the sole call site; a missed tick is not a zero timestamp, and
/// a whole f64 is never torn, so a poisoned clock still carries the current timestamp. The guard is
/// kept with the selector guards until the claim is published (v392h ①-2).
fn hold_local_claim_timestamp(value: &RwLock<f64>) -> Option<std::sync::RwLockReadGuard<'_, f64>> {
    match value.try_read() {
        Ok(guard) => Some(guard),
        Err(std::sync::TryLockError::Poisoned(poisoned)) => Some(poisoned.into_inner()),
        Err(std::sync::TryLockError::WouldBlock) => None,
    }
}

#[cfg(test)]
mod local_clock_guard_tests {
    use super::hold_local_claim_timestamp;

    fn read_local_claim_timestamp(value: &RwLock<f64>) -> Option<f64> {
        hold_local_claim_timestamp(value).map(|clock| *clock)
    }
    use std::{
        sync::{mpsc, Arc, RwLock},
        time::Duration,
    };

    #[test]
    fn local_compare_observation_never_waits_for_timestamp_writer() {
        let cell = Arc::new(RwLock::new(7.25));
        let held = cell.write().unwrap();
        let writer_cell = Arc::clone(&cell);
        let (ready_tx, ready_rx) = mpsc::channel();
        let (done_tx, done_rx) = mpsc::channel();
        let observer = std::thread::spawn(move || {
            ready_tx.send(()).unwrap();
            let _ = done_tx.send(read_local_claim_timestamp(&writer_cell));
        });
        ready_rx.recv_timeout(Duration::from_secs(30)).unwrap();
        let while_busy = done_rx.recv_timeout(Duration::from_secs(2));
        drop(held);
        observer.join().unwrap();
        assert_eq!(
            while_busy,
            Ok(None),
            "busy cannot delay the selector or synthesize a timestamp"
        );
        assert_eq!(read_local_claim_timestamp(&cell), Some(7.25));
    }
}

#[cfg(test)]
mod restart_handoff_tests {
    use super::*;

    fn deps(
        owner: &Arc<PairOwnershipLease>,
        notice: &Arc<RwLock<Option<String>>>,
    ) -> PostPairObservationDeps {
        PostPairObservationDeps {
            paired_pre_target: Arc::new(Mutex::new(None)),
            pair_pre_name: Arc::new(RwLock::new(String::new())),
            pair_binding_generation: Arc::new(|| 8),
            release_pair_binding_if_current: Arc::new(|_: &str, _: u64| false),
            pair_claimed_at: Arc::new(RwLock::new(0.0)),
            pair_release_notice: Arc::clone(notice),
            pair_owner: Arc::clone(owner),
            latched_pre: Arc::new(Mutex::new(None)),
        }
    }

    #[test]
    fn restarted_worker_delivers_a_notice_that_was_busy() {
        let owner = Arc::new(PairOwnershipLease::new());
        let notice = Arc::new(RwLock::new(None));
        let now = Instant::now();
        let mut exiting = PostPairObservation::new(deps(&owner, &notice), now);
        exiting.self_check.adopt_pending(Some((8, 0b010)));
        drop(exiting);

        let mut restarted = PostPairObservation::new(deps(&owner, &notice), now);
        restarted.resume_predecessor_presentation();
        let clock = RwLock::new(0.0);
        let delta = Mutex::new(crate::delta::DeltaResult::default());
        restarted
            .self_check
            .retry_presentation(8, &clock, &notice, &delta, &|_, apply| {
                apply();
                true
            });
        assert_eq!(
            notice.read().unwrap().as_deref(),
            Some("PRE already in use")
        );
        assert!(owner.take_pending_presentation().is_none());
    }
}

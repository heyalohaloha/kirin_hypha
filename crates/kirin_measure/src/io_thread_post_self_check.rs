//! Confirmed conflict handling for one engine-owned POST pair binding.

use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, RwLock};
use std::time::{Duration, Instant};

use crate::delta::DeltaResult;
use crate::record::RecordStateMachine;
use crate::{load_signal_state, SignalState};

use super::policy::SelfCheckReleaseGate;
use super::ReleasePairBindingIfCurrentFn;

pub(super) struct PairSelfCheckState {
    last_check_at: Instant,
    release_gate: SelfCheckReleaseGate,
    observation_generation: Option<u64>,
    pending_presentation: Option<(u64, u8)>,
}

impl PairSelfCheckState {
    pub(super) fn new(now: Instant) -> Self {
        Self {
            last_check_at: now - Duration::from_secs(2),
            release_gate: SelfCheckReleaseGate::default(),
            observation_generation: None,
            pending_presentation: None,
        }
    }

    /// A restarted worker resumes its predecessor's presentation unless it owns a newer one.
    pub(super) fn adopt_pending(&mut self, pending: Option<(u64, u8)>) {
        if self.pending_presentation.is_none() {
            self.pending_presentation = pending;
        }
    }

    pub(super) fn take_pending(&mut self) -> Option<(u64, u8)> {
        self.pending_presentation.take()
    }

    pub(super) fn discard_observation(&mut self) {
        self.release_gate.reset();
        self.observation_generation = None;
    }

    #[allow(clippy::too_many_arguments)]
    pub(super) fn service(
        &mut self,
        now: Instant,
        kirin_root: &Path,
        record_sm: &RecordStateMachine,
        is_playing: &AtomicBool,
        signal_state: &crate::SignalStateWord,
        paired_pre_instance_id: Option<&str>,
        pair_pre_name: &str,
        pair_binding_generation: u64,
        project_hash: &str,
        post_instance_id: &str,
        pair_owner_id: &str,
        pair_claimed_at: f64,
        release_pair_binding_if_current: &ReleasePairBindingIfCurrentFn,
        shared_pair_claimed_at: &RwLock<f64>,
        pair_release_notice: &RwLock<Option<String>>,
        delta_result: &Mutex<DeltaResult>,
        apply_local_reset_if_current: impl Fn(u64, &mut dyn FnMut()) -> bool,
    ) {
        self.retry_presentation(
            pair_binding_generation,
            shared_pair_claimed_at,
            pair_release_notice,
            delta_result,
            &apply_local_reset_if_current,
        );
        if self.observation_generation != Some(pair_binding_generation) {
            self.discard_observation();
            self.observation_generation = Some(pair_binding_generation);
        }
        let transport_playing = is_playing.load(Ordering::Relaxed);
        let release_allowed = !record_sm.is_recording()
            && !transport_playing
            && load_signal_state(signal_state) != SignalState::Active;
        let Some(exact_pre) = paired_pre_instance_id.filter(|_| release_allowed) else {
            self.release_gate.reset();
            return;
        };
        if now.duration_since(self.last_check_at) < Duration::from_secs(1) {
            return;
        }
        self.last_check_at = now;

        let conflict = crate::pair_claim_index::live_claim_owned_by_other(
            kirin_root,
            exact_pre,
            project_hash,
            post_instance_id,
            pair_owner_id,
            pair_claimed_at,
        );
        if !conflict {
            self.release_gate.reset();
            return;
        }
        if !self
            .release_gate
            .observe_conflict(exact_pre, pair_claimed_at)
        {
            return;
        }

        // Re-check Record state and the selector generation inside the owner transition. A stale
        // observation must never release a later rename or re-Record.
        let released = !record_sm.is_recording()
            && release_pair_binding_if_current(pair_pre_name, pair_binding_generation);
        if released {
            log::info!(
                "[POST self_check] reject pair: instance_id={} pair_pre_name={} paired_pre_instance_id={:?} (PRE owned by another POST)",
                post_instance_id,
                pair_pre_name,
                paired_pre_instance_id
            );
            let successor = pair_binding_generation.checked_add(1).unwrap_or(1);
            self.pending_presentation = Some((successor, 0b111));
            self.retry_presentation(
                successor,
                shared_pair_claimed_at,
                pair_release_notice,
                delta_result,
                &apply_local_reset_if_current,
            );
        }
        self.release_gate.reset();
    }

    pub(super) fn retry_presentation(
        &mut self,
        generation: u64,
        clock: &RwLock<f64>,
        notice: &RwLock<Option<String>>,
        delta: &Mutex<DeltaResult>,
        apply: &impl Fn(u64, &mut dyn FnMut()) -> bool,
    ) {
        let Some((expected, mut pending)) = self.pending_presentation else {
            return;
        };
        if generation & crate::io_thread_post::PAIR_GENERATION_UNSETTLED_BIT != 0 {
            return; // The owner is between writes; keep the continuation for the settled value.
        }
        if expected != generation {
            self.pending_presentation = None; // A genuinely newer selection owns these values.
            return;
        }
        // One result lock first; name, exact latch, then generation are tried by the caller.
        // A busy cell remains pending; a delivered notice is not sent again.
        // A release that already wrote 0 under its own guards leaves nothing to reset; taking the
        // write guard here would also hide the clock from an owner that checks it (v392i).
        if pending & 1 != 0 && acknowledge_zero(clock, || {}) {
            pending &= !1;
        }
        if pending & 1 != 0 {
            if let Some(mut value) = try_write_whole_value(clock) {
                if apply(expected, &mut || *value = 0.0) {
                    clock.clear_poison();
                    drop(value);
                    pending &= !1;
                }
            }
        }
        if pending & 2 != 0 {
            let cell = notice;
            if let Some(mut notice) = try_write_whole_value(cell) {
                if apply(expected, &mut || {
                    *notice = Some("PRE already in use".into())
                }) {
                    cell.clear_poison();
                    drop(notice);
                    pending &= !2;
                }
            }
        }
        if pending & 4 != 0
            && crate::sync_recovery::try_lock_recover_if(delta, "POST self_check delta", |value| {
                apply(expected, &mut || *value = DeltaResult::default())
            })
        {
            pending &= !4;
        }
        self.pending_presentation = (pending != 0).then_some((expected, pending));
    }
}

/// The clock and notice cells hold whole values; a panic elsewhere cannot leave them torn, so a
/// poisoned cell is still written and then cleared once the current generation has rewritten it.
fn try_write_whole_value<T>(cell: &RwLock<T>) -> Option<std::sync::RwLockWriteGuard<'_, T>> {
    match cell.try_write() {
        Ok(guard) => Some(guard),
        Err(std::sync::TryLockError::Poisoned(poisoned)) => Some(poisoned.into_inner()),
        Err(std::sync::TryLockError::WouldBlock) => None,
    }
}

fn acknowledge_zero(clock: &RwLock<f64>, before_clear: impl FnOnce()) -> bool {
    let value = match clock.try_read() {
        Ok(guard) => guard,
        Err(std::sync::TryLockError::Poisoned(poisoned)) => poisoned.into_inner(),
        Err(std::sync::TryLockError::WouldBlock) => return false,
    };
    if *value != 0.0 {
        return false;
    }
    before_clear();
    clock.clear_poison();
    drop(value);
    true
}

#[cfg(test)]
mod poison_tests {
    use super::*;
    use crate::{DeltaMode, DeltaSnapshot};

    fn active_delta() -> DeltaResult {
        DeltaResult {
            lufs: Some(1.0),
            mode: DeltaMode::Active,
            last_active: Some(DeltaSnapshot {
                lufs: Some(1.0),
                ..Default::default()
            }),
            ..Default::default()
        }
    }

    #[test]
    fn poisoned_delta_stays_unreadable_until_current_generation_applies() {
        let mut state = PairSelfCheckState::new(Instant::now());
        let clock = RwLock::new(0.0);
        let notice = RwLock::new(None);
        let delta = Mutex::new(active_delta());
        let _ = std::panic::catch_unwind(|| {
            let _held = delta.lock().unwrap();
            panic!("intentional local result fixture");
        });
        state.pending_presentation = Some((8, 0b100));
        state.retry_presentation(8, &clock, &notice, &delta, &|_, _| false);
        assert!(
            delta.try_lock().is_err(),
            "an unavailable reset exposed a stale value"
        );
        assert!(delta.is_poisoned());
        assert_eq!(state.pending_presentation, Some((8, 0b100)));

        state.retry_presentation(8, &clock, &notice, &delta, &|generation, clear| {
            assert_eq!(generation, 8);
            clear();
            true
        });
        assert!(state.pending_presentation.is_none());
        let result = delta.try_lock().unwrap();
        assert!(result.lufs.is_none() && result.last_active.is_none());
    }

    #[test]
    fn poisoned_delta_is_reset_once_for_the_pending_release_generation() {
        use std::cell::Cell;
        let mut state = PairSelfCheckState::new(Instant::now());
        let clock = RwLock::new(0.0);
        let notice = RwLock::new(Some("already delivered".to_owned()));
        let delta = Mutex::new(active_delta());
        let panicked = std::panic::catch_unwind(|| {
            let _held = delta.lock().unwrap();
            panic!("intentional poisoned delta fixture");
        });
        assert!(panicked.is_err());
        assert!(delta.is_poisoned());
        state.pending_presentation = Some((8, 0b100));
        let resets = Cell::new(0);
        let apply = |expected, clear: &mut dyn FnMut()| {
            assert_eq!(expected, 8);
            resets.set(resets.get() + 1);
            clear();
            true
        };

        state.retry_presentation(8, &clock, &notice, &delta, &apply);
        assert_eq!(resets.get(), 1);
        assert!(state.pending_presentation.is_none());
        assert!(!delta.is_poisoned());
        let guard = delta.lock().unwrap();
        assert_eq!(guard.mode, DeltaMode::NoPre);
        assert!(guard.lufs.is_none() && guard.last_active.is_none());
        drop(guard);
        state.retry_presentation(8, &clock, &notice, &delta, &apply);
        assert_eq!(resets.get(), 1);
        assert_eq!(notice.read().unwrap().as_deref(), Some("already delivered"));
    }

    #[test]
    fn poisoned_clock_and_notice_are_rewritten_and_cleared() {
        let mut state = PairSelfCheckState::new(Instant::now());
        let clock = RwLock::new(5.0);
        let notice = RwLock::new(None);
        let delta = Mutex::new(DeltaResult::default());
        let _ = std::panic::catch_unwind(|| {
            let _c = clock.write().unwrap();
            let _n = notice.write().unwrap();
            panic!("intentional selector cell fixture");
        });
        assert!(clock.is_poisoned() && notice.is_poisoned());
        state.pending_presentation = Some((8, 0b011));
        state.retry_presentation(8, &clock, &notice, &delta, &|_, clear| {
            clear();
            true
        });
        assert!(state.pending_presentation.is_none());
        assert!(!clock.is_poisoned() && !notice.is_poisoned());
        assert_eq!(*clock.read().unwrap(), 0.0);
        assert_eq!(
            notice.read().unwrap().as_deref(),
            Some("PRE already in use")
        );
    }

    #[test]
    fn zero_recovery_excludes_a_new_poisoning_writer() {
        let clock = RwLock::new(0.0);
        let poison = |stamp| {
            assert!(std::panic::catch_unwind(|| {
                let mut guard = clock.write().unwrap();
                *guard = stamp;
                panic!("writer failed");
            })
            .is_err());
        };
        poison(0.0);
        assert!(acknowledge_zero(&clock, || {
            assert!(matches!(
                clock.try_write(),
                Err(std::sync::TryLockError::WouldBlock)
            ));
        }));
        assert!(!clock.is_poisoned());
        poison(9.0);
        assert!(!acknowledge_zero(&clock, || panic!("new value")));
        assert_eq!(*clock.read().unwrap_err().into_inner(), 9.0);
    }

    #[test]
    fn poisoned_zero_clock_is_done_and_left_without_poison() {
        let mut state = PairSelfCheckState::new(Instant::now());
        let clock = RwLock::new(0.0);
        let notice = RwLock::new(None);
        let delta = Mutex::new(DeltaResult::default());
        let _ = std::panic::catch_unwind(|| {
            let _c = clock.write().unwrap();
            panic!("intentional released clock fixture");
        });
        assert!(clock.is_poisoned());
        state.pending_presentation = Some((8, 0b001));
        state.retry_presentation(8, &clock, &notice, &delta, &|_, _| false);
        assert!(state.pending_presentation.is_none());
        assert!(!clock.is_poisoned());
        assert_eq!(*clock.read().unwrap(), 0.0);
    }
}

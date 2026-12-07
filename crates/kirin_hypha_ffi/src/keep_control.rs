//! Serialized, non-audio Keep and Stop controls.
use super::*;

// A failed read is not evidence that there is no scoped generation.
#[derive(Debug, PartialEq, Eq)]
enum StopTarget<T, E> {
    Exact(T),
    LegacyAbsent,
    Unresolved(E),
}

fn classify_stop_target<T, E>(result: Result<Option<T>, E>) -> StopTarget<T, E> {
    match result {
        Ok(Some(generation)) => StopTarget::Exact(generation),
        Ok(None) => StopTarget::LegacyAbsent,
        Err(error) => StopTarget::Unresolved(error),
    }
}

// Non-cloneable work token: a worker cannot resolve or substitute a new generation.
// Local stop and durable receipt are deliberately not part of this token.
struct PinnedStop<T> {
    target: T,
}

impl<T> PinnedStop<T> {
    fn new(target: T) -> Self {
        Self { target }
    }

    fn perform<E>(
        self,
        mark_exact: impl FnOnce(&T) -> Result<(), E>,
        notify_exact: impl FnOnce(&T),
    ) -> Result<(), E> {
        mark_exact(&self.target)?;
        notify_exact(&self.target);
        Ok(())
    }
}

#[cfg(test)]
mod stop_target_route_tests {
    use super::{classify_stop_target, PinnedStop, StopTarget};

    #[test]
    fn exact_authority_is_retained_without_fallback() {
        assert_eq!(
            classify_stop_target::<_, &str>(Ok(Some(17))),
            StopTarget::Exact(17)
        );
    }

    #[test]
    fn successful_absence_alone_offers_legacy_compatibility() {
        assert_eq!(
            classify_stop_target::<u64, &str>(Ok(None)),
            StopTarget::LegacyAbsent
        );
    }

    #[test]
    fn failed_lookup_does_not_offer_unscoped_write() {
        assert_eq!(
            classify_stop_target::<u64, _>(Err("read failed")),
            StopTarget::Unresolved("read failed")
        );
    }

    #[test]
    fn pinned_stop_reports_the_original_generation_after_change() {
        let current = std::cell::Cell::new(17);
        let work = PinnedStop::new(current.get());
        current.set(18);
        let published = std::cell::Cell::new(None);
        let result = work.perform(
            |target| {
                if *target == 17 {
                    Ok(())
                } else {
                    Err("target changed")
                }
            },
            |target| published.set(Some(*target)),
        );
        assert_eq!(result, Ok(()));
        assert_eq!(published.get(), Some(17));
        assert_eq!(current.get(), 18);
    }

    #[test]
    fn pinned_stop_failed_terminal_write_never_notifies() {
        let work = PinnedStop::new(17);
        let called = std::cell::Cell::new(false);
        let result = work.perform(|_| Err("unavailable"), |_| called.set(true));
        assert_eq!(result, Err("unavailable"));
        assert!(!called.get());
    }
}

// A post-link receipt can check which FFI was actually linked. Reading the
// witness prevents link-time optimisation from removing it from the shell.
const KEEP_POLICY_MARKER_LEN: usize = b"KIRIN_HYPHA_KEEP_V1:CLOSED".len();
#[used]
static KEEP_POLICY_MARKER: [u8; KEEP_POLICY_MARKER_LEN] = if kirin_measure::NEW_KEEP_STARTS_ENABLED
{
    *b"KIRIN_HYPHA_KEEP_V1:ACTIVE"
} else {
    *b"KIRIN_HYPHA_KEEP_V1:CLOSED"
};

// Private native-shell link symbol, not a setting or the public C header ABI.
#[no_mangle]
pub extern "C" fn kirin_hypha_native_keep_starts_enabled() -> bool {
    catch_unwind(|| {
        // SAFETY: the last byte is in the immutable, live, statically sized array.
        unsafe { std::ptr::read_volatile(&KEEP_POLICY_MARKER[KEEP_POLICY_MARKER_LEN - 1]) == b'E' }
    })
    .unwrap_or(false)
}

#[cfg(test)]
#[test]
fn native_keep_start_policy_matches_build_feature() {
    assert_eq!(
        kirin_hypha_native_keep_starts_enabled(),
        cfg!(feature = "keep-starts-test-open")
    );
}

#[cfg(all(test, not(feature = "keep-starts-test-open")))]
#[test]
fn native_keep_closed_rejects_single_stage_and_resume_without_changing_roster() {
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    let old_roster = vec![(
        "fixture-project".into(),
        "fixture-post".into(),
        "fixture-pre".into(),
    )];
    *engine.audition.tail_group.lock().unwrap() = Some(old_roster.clone());
    assert!(!engine.keep());
    assert!(!engine.keep_all());
    assert!(!engine.keep_all_impl(true));
    assert!(!engine.stage_all_keep_roster());
    assert_eq!(
        *engine.audition.tail_group.lock().unwrap(),
        Some(old_roster)
    );
    assert!(!engine.record_sm.is_recording());
}

impl KirinHyphaEngine {
    /// Prepare this POST's selected PRE pair without blocking the host on writer readiness.
    pub fn keep(&self) -> bool {
        if !kirin_measure::NEW_KEEP_STARTS_ENABLED {
            return false;
        }
        let control = self
            .keep_control
            .lock()
            .unwrap_or_else(|error| error.into_inner());
        self.keep_with_optional_generation(None, &control)
    }

    pub(super) fn keep_with_optional_generation(
        &self,
        generation: Option<&CaptureGeneration>,
        control: &std::sync::MutexGuard<'_, ()>,
    ) -> bool {
        if generation.is_none() {
            clear_keep_action_notice(&self.keep_action_notice);
        }
        if self.reject_unsupported_record_action(generation.is_none()) {
            return false;
        }
        if self.audition.tail_pending.load(Ordering::Acquire) {
            return false;
        }
        let (project_hash, post_iid, daw) = {
            let id = match self.identity.lock() {
                Ok(g) => g,
                Err(_) => return false,
            };
            if id.project_hash.is_empty() || id.instance_id.is_empty() {
                return false; // 未 enable_post_writes
            }
            (
                id.project_hash.clone(),
                id.instance_id.clone(),
                id.daw_session_uuid.clone(),
            )
        };
        // Direct Keep and the broadcast receiver share the same pair/generation entry.
        let pair_target = self.pair_binding.desired_name();
        let paired_pre_target = self.pair_binding.recording_pre();
        let latched_pre = self.pair_binding.latched_pre();
        let license = self.license.refresh_for_user_action();
        resolve_and_enter_keep(
            control,
            &self.keep_control,
            license,
            &self.record_sm,
            &pair_target,
            &paired_pre_target,
            &project_hash,
            &post_iid,
            &daw,
            &latched_pre,
            &self.record_error_message, // persistent producer/I/O fault channel
            &self.keep_action_notice,
            &self.keep_phase,
            &self.keep_phase_generation_started_at_ms,
            &self.keep_record_generation,
            None,
            generation,
            generation.is_some(),
        )
    }

    /// Retire the preparation and release this pair back to Watch.
    pub fn stop(&self) {
        let control = self
            .keep_control
            .lock()
            .unwrap_or_else(|error| error.into_inner());
        self.clear_keep_preparation(&control);
        // Stop preserves the exact pair identity for a later WAV Drop. Reservation release and
        // record_signal teardown still share the same resolver with broadcast Stop.
        let (project_hash, post_iid) = match self.identity.lock() {
            Ok(id) => (id.project_hash.clone(), id.instance_id.clone()),
            Err(_) => (String::new(), String::new()),
        };
        let paired_pre_target = self.pair_binding.recording_pre();
        resolve_and_exit_stop(
            &self.record_sm,
            &self.record_ingress,
            &paired_pre_target,
            &project_hash,
            &post_iid,
            Some(ReleaseReason::ManualStop),
        );
    }

    /// Retire local preparation, broadcast All Stop, and release this pair.
    pub fn stop_all(&self) {
        let _ = self.stop_all_dispatch();
    }

    pub(super) fn stop_all_dispatch(&self) -> Option<std::thread::JoinHandle<()>> {
        let control = self
            .keep_control
            .lock()
            .unwrap_or_else(|error| error.into_inner());
        self.clear_keep_preparation(&control);
        let post_iid = match self.identity.lock() {
            Ok(id) => id.instance_id.clone(),
            Err(_) => String::new(),
        };
        let project_hash = read_shared_id(&self.project_hash_cell);
        let daw = read_shared_id(&self.daw_session_id_cell);
        let dispatch = if project_hash.is_empty() || post_iid.is_empty() {
            None
        } else {
            StoragePaths::default_platform().ok().and_then(|p| {
                let base = p.plugin_data_dir();
                // Capture the exact target before releasing the local control lease. A queued
                // Stop may never resolve a newer generation on the worker.
                let active = classify_stop_target(kirin_measure::read_stop_target_generation(
                    &base,
                    &project_hash,
                    &post_iid,
                ));
                let active = match active {
                    StopTarget::Exact(generation) => StopTarget::Exact(PinnedStop::new(generation)),
                    StopTarget::LegacyAbsent => StopTarget::LegacyAbsent,
                    StopTarget::Unresolved(error) => StopTarget::Unresolved(error),
                };
                match std::thread::Builder::new()
                    .name("hypha-all-stop".into())
                    .spawn(move || {
                        let work = match active {
                            StopTarget::Exact(work) => work,
                            StopTarget::LegacyAbsent => {
                                let _ = write_stop_broadcast(&base, &project_hash, &post_iid, daw);
                                return;
                            }
                            StopTarget::Unresolved(error) => {
                                eprintln!("All Stop generation lookup failed: {error}");
                                return;
                            }
                        };
                        let result = work.perform(
                            |generation| {
                                mark_generation_terminal(
                                    &base,
                                    generation,
                                    GenerationTerminalReason::AllStop,
                                )
                                .map(|_| ())
                            },
                            |generation| {
                                let projects = generation
                                    .members
                                    .iter()
                                    .map(|member| member.project_hash.as_str())
                                    .collect::<std::collections::BTreeSet<_>>();
                                for ph in projects {
                                    if let Err(error) = write_stop_broadcast_for_generation(
                                        &base,
                                        ph,
                                        &post_iid,
                                        generation.daw_session_id.clone(),
                                        generation.host_process_id,
                                        generation,
                                    ) {
                                        eprintln!("All Stop generation broadcast failed: {error}");
                                    }
                                }
                            },
                        );
                        if let Err(error) = result {
                            eprintln!("All Stop terminal write failed: {error}");
                        }
                    }) {
                    Ok(worker) => Some(worker),
                    Err(error) => {
                        eprintln!("All Stop worker dispatch failed: {error}");
                        None
                    }
                }
            })
        };
        let (project_hash, post_iid) = match self.identity.lock() {
            Ok(id) => (id.project_hash.clone(), id.instance_id.clone()),
            Err(_) => (String::new(), String::new()),
        };
        let paired_pre_target = self.pair_binding.recording_pre();
        resolve_and_exit_stop(
            &self.record_sm,
            &self.record_ingress,
            &paired_pre_target,
            &project_hash,
            &post_iid,
            Some(ReleaseReason::AllStop),
        );
        dispatch
    }

    fn clear_keep_preparation(&self, _control: &std::sync::MutexGuard<'_, ()>) {
        clear_keep_action_notice(&self.keep_action_notice);
        self.keep_phase_generation_started_at_ms
            .store(0, Ordering::Release);
        self.keep_record_generation.store(0, Ordering::Release);
        self.keep_phase
            .store(KIRIN_KEEP_PHASE_IDLE, Ordering::Release);
    }
}

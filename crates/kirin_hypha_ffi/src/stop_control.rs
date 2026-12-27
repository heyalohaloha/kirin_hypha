//! Non-audio Stop controls.
use super::*;

const ALL_STOP_UNCONFIRMED: &str = "All Stop could not be confirmed. Check POSTs still recording.";

fn publish_stop_dispatch_failure(notice: &RwLock<Option<String>>) {
    if let Ok(mut target) = notice.write() {
        *target = Some(ALL_STOP_UNCONFIRMED.into());
    }
}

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

impl KirinHyphaEngine {
    /// Release this pair back to Watch.
    pub fn stop(&self) {
        let _control = self
            .record_control
            .lock()
            .unwrap_or_else(|error| error.into_inner());
        clear_pair_action_notice(&self.pair_action_notice);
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

    /// Broadcast All Stop and release this pair.
    pub fn stop_all(&self) {
        let _ = self.stop_all_dispatch();
    }

    pub(super) fn stop_all_dispatch(&self) -> Option<std::thread::JoinHandle<()>> {
        let _control = self
            .record_control
            .lock()
            .unwrap_or_else(|error| error.into_inner());
        clear_pair_action_notice(&self.pair_action_notice);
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
                let stop_notice = Arc::clone(&self.pair_action_notice);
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
                                if write_stop_broadcast(&base, &project_hash, &post_iid, daw)
                                    .is_err()
                                {
                                    publish_stop_dispatch_failure(&stop_notice);
                                }
                                return;
                            }
                            StopTarget::Unresolved(error) => {
                                eprintln!("All Stop generation lookup failed: {error}");
                                publish_stop_dispatch_failure(&stop_notice);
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
                                        publish_stop_dispatch_failure(&stop_notice);
                                    }
                                }
                            },
                        );
                        if let Err(error) = result {
                            eprintln!("All Stop terminal write failed: {error}");
                            publish_stop_dispatch_failure(&stop_notice);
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
        if dispatch.is_none() {
            publish_stop_dispatch_failure(&self.pair_action_notice);
        }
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
}

#[cfg(test)]
mod stop_target_route_tests {
    use super::{classify_stop_target, PinnedStop, StopTarget};

    #[test]
    fn all_stop_dispatch_failure_reports_unconfirmed_without_persistent_error() {
        use super::{publish_stop_dispatch_failure, ALL_STOP_UNCONFIRMED};
        let notice = std::sync::RwLock::new(None);
        publish_stop_dispatch_failure(&notice);
        assert_eq!(
            notice.write().unwrap().take().as_deref(),
            Some(ALL_STOP_UNCONFIRMED)
        );
        assert!(notice.read().unwrap().is_none());
    }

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

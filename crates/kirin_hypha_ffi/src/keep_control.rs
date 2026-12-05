//! Serialized, non-audio Keep and Stop controls.
use super::*;

impl KirinHyphaEngine {
    /// Prepare this POST's selected PRE pair without blocking the host on writer readiness.
    pub fn keep(&self) -> bool {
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
                let active = match kirin_measure::read_stop_target_generation(
                    &base,
                    &project_hash,
                    &post_iid,
                ) {
                    Ok(active) => active,
                    Err(error) => {
                        eprintln!("All Stop generation lookup failed: {error}");
                        None
                    }
                };
                match std::thread::Builder::new()
                    .name("hypha-all-stop".into())
                    .spawn(move || {
                        let sent = active.as_ref().is_some_and(|generation| {
                            if let Err(error) = mark_generation_terminal(
                                &base,
                                generation,
                                GenerationTerminalReason::AllStop,
                            ) {
                                eprintln!("All Stop terminal write failed: {error}");
                                return false;
                            }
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
                            // The exact terminal fact is committed. Never replace a
                            // partially delivered generation notice with an unscoped one.
                            true
                        });
                        if !sent {
                            let _ = write_stop_broadcast(&base, &project_hash, &post_iid, daw);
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

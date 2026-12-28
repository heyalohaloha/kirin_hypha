//! Non-RT pair-selection transitions shared by explicit and restored selection.
use super::*;

#[derive(Debug, Eq, PartialEq, Clone, Copy)]
#[repr(u8)]
pub(crate) enum PairCandidateResult {
    Rejected = 0,
    Selected = 1,
    Contended = 2,
}

/// Select one exact PRE with explicit manual/automatic intent (0 rejected, 1 selected,
/// 2 automatic contention). UI thread only; never accepts unknown ownership.
///
/// # Safety
/// Non-null pointers must be a live engine and a readable NUL-terminated C string.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_select_pair_candidate_with_intent(
    handle: *mut KirinHyphaEngine,
    instance_id: *const c_char,
    automatic: bool,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return PairCandidateResult::Rejected as u8;
        }
        let instance_id = unsafe { read_c_str(instance_id) };
        unsafe { (*handle).select_pair_candidate(&instance_id, automatic) as u8 }
    }))
    .unwrap_or(PairCandidateResult::Rejected as u8)
}

/// # Safety
/// Same as select_pair_candidate_with_intent. Non-null callback/context must remain valid
/// for this synchronous non-RT call. The callback cannot re-enter pair selection.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_select_pair_candidate_guarded(
    handle: *mut KirinHyphaEngine,
    instance_id: *const c_char,
    automatic: bool,
    context: *mut std::ffi::c_void,
    before_commit: Option<unsafe extern "C" fn(*mut std::ffi::c_void)>,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return PairCandidateResult::Rejected as u8;
        };
        let Some(before_commit) = before_commit else {
            return PairCandidateResult::Rejected as u8;
        };
        let instance_id = unsafe { read_c_str(instance_id) };
        engine.select_pair_candidate_at_with_hook(
            &instance_id,
            &PlatformPaths::current_kirin_tmp_root(),
            automatic,
            || unsafe { before_commit(context) },
        ) as u8
    }))
    .unwrap_or(PairCandidateResult::Rejected as u8)
}

#[cfg(feature = "native-test-support")]
#[path = "native_pair_selection_fixture.rs"]
mod native_pair_selection_fixture;

impl KirinHyphaEngine {
    pub(crate) fn begin_pair_reselection(&self) -> (String, String) {
        let (project_hash, post_iid) = match self.identity.lock() {
            Ok(id) => (id.project_hash.clone(), id.instance_id.clone()),
            Err(_) => (String::new(), String::new()),
        };
        if !project_hash.is_empty() && !post_iid.is_empty() {
            if let Ok(paths) = StoragePaths::default_platform() {
                let _ = mark_released_with_reason(
                    &paths.plugin_data_dir(),
                    &project_hash,
                    &post_iid,
                    ReleaseReason::ManualStop,
                );
            }
        }
        kirin_measure::cleanup::exit_record_releasing_unattached_lane(
            &self.record_sm,
            &self.record_ingress,
        );
        (project_hash, post_iid)
    }

    pub(crate) fn finish_pair_reselection(
        &self,
        transition: PairTargetTransition,
        project_hash: &str,
        post_iid: &str,
    ) {
        if !transition.changed {
            return;
        }
        self.spectrum
            .set_pair_authority_revision(transition.generation);
        if let Some(exchange) = self.meter_delta_history.as_ref() {
            exchange.set_pair_authority_revision(transition.generation);
        }
        if !project_hash.is_empty() && !post_iid.is_empty() {
            if let (Some(pre), Ok(paths)) = (
                transition.previous_pre_instance_id.as_deref(),
                StoragePaths::default_platform(),
            ) {
                reservation::release_pairing(&paths.plugin_data_dir(), project_hash, pre, post_iid);
            }
        }
        self.preset_available.store(false, Ordering::Release);
        *self
            .delta_result
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner()) = DeltaResult::default();
        if let Ok(mut error) = self.record_error_message.write() {
            *error = None;
        }
    }

    /// 対 PRE 名（pair target）を設定する（B-061 3d-b / identity.name 結合を解く）。
    /// io_thread と Arc 共有のため `enable_post_writes` 後でも live に反映される。
    pub fn set_pair_target(&self, name: String) {
        if self.identity_registration_pending() {
            return;
        }
        // B-071: sanitize（ASCII graphic + space / max 16）で PRE 名と同一語彙に正規化する
        // 単一情報源（kirin_measure::sanitize_name）。select_target_pre は sanitized な PRE 名と
        // 照合するため、pair target も同じ正規化を通す。
        let sanitized = sanitize_name(&name);
        if !self.pair_binding.name_change_required(&sanitized) {
            return;
        }

        // Publish Released before leaving Record so an ACK poller cannot re-enter the old session.
        let (project_hash, post_iid) = self.begin_pair_reselection();
        let transition = self.pair_binding.replace_name(sanitized);
        self.finish_pair_reselection(transition, &project_hash, &post_iid);
    }

    /// Bind one exact PRE selected from the dropdown. The instance latch is the sole selection
    /// authority; the human name is display metadata only.
    pub fn set_pair_candidate(&self, instance_id: &str) -> bool {
        self.select_pair_candidate(instance_id, false) == PairCandidateResult::Selected
    }

    pub(crate) fn select_pair_candidate(
        &self,
        instance_id: &str,
        automatic: bool,
    ) -> PairCandidateResult {
        self.select_pair_candidate_at(
            instance_id,
            &PlatformPaths::current_kirin_tmp_root(),
            automatic,
        )
    }

    fn select_pair_candidate_at(
        &self,
        instance_id: &str,
        kirin_root: &std::path::Path,
        automatic: bool,
    ) -> PairCandidateResult {
        self.select_pair_candidate_at_with_hook(instance_id, kirin_root, automatic, || ())
    }

    fn select_pair_candidate_at_with_hook(
        &self,
        instance_id: &str,
        kirin_root: &std::path::Path,
        automatic: bool,
        before_commit: impl FnOnce(),
    ) -> PairCandidateResult {
        use kirin_measure::ManualPairSelection;
        if self.identity_registration_pending() {
            return PairCandidateResult::Rejected;
        }
        let project_hash = read_shared_id(&self.project_hash_cell);
        let daw = read_shared_id(&self.daw_session_id_cell);
        let (selected, name) = match kirin_measure::resolve_exact_live_pre_pair_choice(
            kirin_root,
            instance_id,
            &project_hash,
            &daw,
        ) {
            Ok(Some(choice)) => choice,
            Ok(None) => return PairCandidateResult::Rejected,
            Err(kirin_measure::DuplicatePreIdentity) => {
                if !automatic {
                    if let Ok(mut notice) = self.pair_action_notice.write() {
                        *notice = Some("Two PRE instances share an identity. Use a fresh PRE instance and select it on the intended measurement track.".into());
                    }
                }
                return PairCandidateResult::Rejected;
            }
        };
        let name = sanitize_name(&name);
        let latch = latch_selected_pre(name.clone(), selected);
        if self.pair_binding.matches_exact(&name, &latch) {
            return PairCandidateResult::Selected;
        }
        let post_instance_id = self
            .identity
            .lock()
            .map(|identity| identity.instance_id.clone())
            .unwrap_or_default();
        #[cfg(feature = "native-test-support")]
        let fixture_lock = automatic
            .then(|| native_pair_selection_fixture::hold_once(kirin_root, instance_id))
            .flatten();
        let observation = kirin_measure::inspect_manual_pair_selection(
            kirin_root,
            instance_id,
            &project_hash,
            &post_instance_id,
        );
        #[cfg(feature = "native-test-support")]
        native_pair_selection_fixture::record(fixture_lock, observation);
        if observation != ManualPairSelection::Available {
            if automatic && observation == ManualPairSelection::Contended {
                return PairCandidateResult::Contended;
            }
            // An unavailable owner observation cannot authorize selection.
            if !automatic {
                if let Ok(mut notice) = self.pair_action_notice.write() {
                    let message = match observation {
                        ManualPairSelection::OwnedByOther => "PRE already in use",
                        _ => "Could not confirm whether this PRE is in use. Select it again.",
                    };
                    *notice = Some(message.to_string());
                }
            }
            return PairCandidateResult::Rejected;
        }
        if !kirin_measure::pair_commit_budget::allowed() {
            return PairCandidateResult::Rejected;
        }
        // Failed lookup, contention, the same exact pair and budget rejection
        // have all returned. Fence old output before publishing new authority.
        before_commit();
        let (project_hash, post_iid) = self.begin_pair_reselection();
        let transition = self.pair_binding.replace_exact(name, latch);
        self.finish_pair_reselection(transition, &project_hash, &post_iid);
        PairCandidateResult::Selected
    }

    /// Restore one exact PRE selected in a saved DAW document without scanning the live registry.
    /// The fixed path may not exist yet because hosts restore plugin instances in arbitrary order;
    /// the latch remains Waiting and becomes Paired as soon as that PRE publishes at the same path.
    pub fn restore_pair_candidate(&self, pre_project_hash: &str, instance_id: &str) -> bool {
        if self.identity_registration_pending() {
            return false;
        }
        let desired_name = self
            .pair_binding
            .desired_name()
            .read()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
            .clone();
        let daw_session_id = self
            .identity
            .lock()
            .map(|identity| identity.daw_session_uuid.clone())
            .unwrap_or_default();
        let Some(latch) = restored_pair_latch(
            &PlatformPaths::current_kirin_tmp_root(),
            pre_project_hash,
            &daw_session_id,
            &desired_name,
            instance_id,
            current_host_process_id(),
        ) else {
            return false;
        };
        if self.pair_binding.matches_exact(&desired_name, &latch) {
            return true;
        }

        let (project_hash, post_iid) = self.begin_pair_reselection();
        let transition = self.pair_binding.replace_exact(desired_name, latch);
        self.finish_pair_reselection(transition, &project_hash, &post_iid);
        true
    }
}

#[cfg(test)]
#[path = "pair_control_ffi_tests.rs"]
mod tests;

//! Test-only fixture for measuring and saving a single paired Record.
//! No menu, production C ABI, broadcast, timeout UI or project restore can enter this path.
use super::*;
use kirin_measure::{
    capture_generation::record_fixture::RecordFixture, CaptureGenerationTransaction,
};

/// This exact earlier-writer state is the only reason this fixture may retry.
fn earlier_record_writer_is_closing(error: &kirin_measure::CaptureGenerationError) -> bool {
    matches!(error, kirin_measure::CaptureGenerationError::Io(io)
        if io.kind() == std::io::ErrorKind::WouldBlock
            && io.to_string() == "another capture generation is still active")
}

impl KirinHyphaEngine {
    pub fn fixture_record_ready(&self) -> bool {
        self.fixture_ready.load(Ordering::Acquire) && self.is_recording()
    }

    pub fn start_record_fixture(&self) -> bool {
        let _guard = self.record_control.lock().unwrap();
        clear_pair_action_notice(&self.pair_action_notice);
        if !self.supports_record_workflow()
            || self.is_recording()
            || self.audition.blocks_record()
            || self.audition.tail_pending.load(Ordering::Acquire)
            || self.license.refresh_for_user_action() != License::Os
        {
            return false;
        }
        let (project, post, daw) = {
            let id = self.identity.lock().unwrap();
            (
                id.project_hash.clone(),
                id.instance_id.clone(),
                id.daw_session_uuid.clone(),
            )
        };
        let name = self.pair_binding.desired_name().read().unwrap().clone();
        let latch = self.pair_binding.latched_pre();
        let Some(pre) = kirin_measure::resolve_arm_target_for_post_project_in_session(
            &PlatformPaths::current_kirin_tmp_root(),
            &name,
            &project,
            &daw,
            &latch,
        ) else {
            return false;
        };
        let target = pre.instance_id.clone();
        let Ok(paths) = StoragePaths::default_platform() else {
            return false;
        };
        let base = paths.plugin_data_dir();
        let generation = kirin_measure::CaptureGeneration::new_single_named(
            project.clone(),
            post.clone(),
            target.clone(),
            daw.clone(),
            current_host_process_id(),
            Some(name.clone()),
        );
        let Some(scope) = RecordFixture::acquire(&generation) else {
            return false;
        };
        let mut tx = match CaptureGenerationTransaction::begin(&base, &generation) {
            Ok(tx) => tx,
            Err(error) => {
                if earlier_record_writer_is_closing(&error) {
                    *self.pair_action_notice.write().unwrap() =
                        Some("Record fixture: previous writer closing".into());
                }
                return false;
            }
        };
        let created = match reservation::reserve_pairing(&base, &project, &target, &post) {
            Ok(reservation::ReserveOutcome::Created) => true,
            Ok(reservation::ReserveOutcome::AlreadyReserved) => false,
            _ => return false,
        };
        if kirin_measure::count_distinct_pairings(&base, &project)
            > kirin_measure::MAX_ACTIVE_PER_PROJECT
        {
            if created {
                reservation::release_pairing(&base, &project, &target, &post);
            }
            *self.pair_action_notice.write().unwrap() = Some("Maximum 12 pairs reached".into());
            return false;
        }
        if tx.stage().is_err()
            || kirin_measure::write_pending_claiming_expected_and_clock_for_generation(
                &base,
                &project,
                &post,
                target.clone(),
                daw,
                None,
                &generation,
            )
            .is_err()
        {
            if created {
                reservation::release_pairing(&base, &project, &target, &post);
            }
            return false;
        }
        *self.record_error_message.write().unwrap() = None;
        // A stopped PRE may have no display latch yet. Bind the exact instance before playback.
        *self.pair_binding.recording_pre().lock().unwrap() = Some(target.clone());
        *latch.lock().unwrap() = Some(LatchedPre {
            name,
            instance_id: target,
            project_dir: pre.project_dir,
            pre_json: pre.pre_json,
            daw_session_id: pre.daw_session_id,
            host_process_id: pre.host_process_id,
            readiness: kirin_measure::LatchedPreReadiness::Confirmed,
        });
        let ready = Arc::clone(&self.fixture_ready);
        let notice = Arc::clone(&self.pair_action_notice);
        ready.store(false, Ordering::Release);
        tx.commit_when_ready_async(
            kirin_measure::CAPTURE_PRODUCER_READY_TIMEOUT,
            move |outcome| {
                drop(scope);
                match outcome {
                    Ok(()) => ready.store(true, Ordering::Release),
                    Err(error) => {
                        if let Ok(mut message) = notice.write() {
                            *message = Some(format!("Record fixture failed: {error:?}"));
                        }
                    }
                }
            },
        )
        .is_ok()
    }
}

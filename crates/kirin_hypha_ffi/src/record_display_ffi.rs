//! Record display snapshot to its C ABI form (UI thread only).
use super::*;

fn to_c_record_display(
    snapshot: RecordDisplaySnapshot,
    current_pair: Option<(&str, &str, u64)>,
) -> KirinRecordDisplay {
    let has_measure = snapshot.measure.is_some() as u8;
    let has_session = snapshot.summary.is_some() as u8;
    let has_delta = snapshot.delta.is_some() as u8;
    let pair_matches_current = matches!(
        (snapshot.pair.as_ref(), current_pair),
        (Some(recorded), Some((project, pre, generation)))
            if recorded.project_hash == project && recorded.pre_instance_id == pre
                && recorded.binding_generation == generation
    ) as u8;
    KirinRecordDisplay {
        phase: record_display_phase_to_abi(snapshot.status),
        has_measure,
        has_session,
        has_delta,
        generation: snapshot.generation,
        measure: snapshot
            .measure
            .as_ref()
            .map_or_else(|| to_c_result(&MeasureResult::default()), to_c_result),
        session: snapshot
            .summary
            .as_ref()
            .map_or_else(|| to_c_session(&SessionSummary::default()), to_c_session),
        delta: snapshot
            .delta
            .as_ref()
            .map_or_else(|| to_c_delta(&DeltaResult::default()), to_c_delta),
        pair_matches_current,
        close_artifact: snapshot.artifact as u8,
    }
}

/// Record表示スナップショットを`out`へ書く。UI Thread専用。
///
/// # Safety
/// `handle`/`out`は有効。`out`は書込可能な`KirinRecordDisplay`。
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_record_display(
    handle: *mut KirinHyphaEngine,
    out: *mut KirinRecordDisplay,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() || out.is_null() {
            return false;
        }
        let Some(snapshot) = (unsafe { &*handle }).poll_record_display() else {
            return false;
        };
        let exact = (unsafe { &*handle })
            .pair_binding
            .try_observation_snapshot()
            .and_then(|binding| binding.exact);
        let current = exact.as_ref().map(|pair| {
            (
                pair.project_hash.as_str(),
                pair.pre_instance_id.as_str(),
                pair.generation,
            )
        });
        unsafe { *out = to_c_record_display(snapshot, current) };
        true
    }))
    .unwrap_or(false)
}

/// Read the last closed Record's audio-binding notice without waiting for the IO worker.
/// -1 means the snapshot is temporarily unavailable, 0 means no notice, 1 means waiting.
///
/// # Safety
/// `handle` must be null or a live engine pointer.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_record_wav_binding_status(
    handle: *const KirinHyphaEngine,
) -> i32 {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return -1;
        }
        unsafe { (*handle).record_sm.try_record_wav_binding_pending() }.map_or(-1, i32::from)
    }))
    .unwrap_or(-1)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn record_display_marshalling_keeps_presence_flags_and_short_term_values() {
        let snapshot = RecordDisplaySnapshot {
            generation: 19,
            status: RecordDisplayStatus::Finalized,
            measure: Some(MeasureResult {
                lufs_m: Some(-14.0),
                lufs_s: Some(-13.5),
                ..MeasureResult::default()
            }),
            summary: Some(SessionSummary {
                lufs_i: Some(-14.2),
                lra: Some(3.0),
                max_true_peak: Some(-0.7),
                layout: None,
            }),
            delta: Some(DeltaResult {
                lufs: Some(0.2),
                lufs_s: Some(0.4),
                ..DeltaResult::default()
            }),
            pair: Some(kirin_measure::RecordDisplayPair {
                project_hash: "project-a".into(),
                pre_instance_id: "pre-19".into(),
                binding_generation: 7,
            }),
            ..RecordDisplaySnapshot::default()
        };
        let out = to_c_record_display(snapshot, Some(("project-a", "pre-19", 7)));
        assert_eq!(out.phase, KIRIN_RECORD_DISPLAY_RESULT_HOLD);
        assert_eq!(out.generation, 19);
        assert_eq!((out.has_measure, out.has_session, out.has_delta), (1, 1, 1));
        assert_eq!(out.pair_matches_current, 1);
        assert_eq!((out.measure.lufs_s, out.delta.lufs_s), (-13.5, 0.4));
        assert_eq!(out.session.lufs_i, -14.2);
    }

    #[test]
    fn absent_record_values_are_flagged_and_marshaled_as_nan() {
        let out = to_c_record_display(RecordDisplaySnapshot::default(), None);
        assert_eq!(out.phase, KIRIN_RECORD_DISPLAY_WATCH);
        assert_eq!((out.has_measure, out.has_session, out.has_delta), (0, 0, 0));
        assert_eq!(out.pair_matches_current, 0);
        assert!(out.measure.lufs_m.is_nan());
        assert!(out.measure.lufs_s.is_nan());
        assert!(out.session.lufs_i.is_nan());
        assert!(out.delta.lufs_s.is_nan());
    }

    #[test]
    fn changed_pair_cannot_claim_a_held_delta() {
        let snapshot = RecordDisplaySnapshot {
            pair: Some(kirin_measure::RecordDisplayPair {
                project_hash: "project-a".into(),
                pre_instance_id: "pre-original".into(),
                binding_generation: 7,
            }),
            ..RecordDisplaySnapshot::default()
        };
        assert_eq!(
            to_c_record_display(snapshot.clone(), Some(("project-a", "pre-other", 7)))
                .pair_matches_current,
            0
        );
        assert_eq!(
            to_c_record_display(snapshot, Some(("project-a", "pre-original", 7)))
                .pair_matches_current,
            1
        );
    }

    #[test]
    fn held_record_delta_matches_only_the_exact_current_pre() {
        let (keep_worker, wait) = std::sync::mpsc::channel::<()>();
        let engine = KirinHyphaEngine::new_with_initial_measure(
            48_000,
            kirin_measure::channel_layout::ChannelLayout::stereo(),
            Some(std::thread::spawn(move || {
                let _ = wait.recv();
            })),
        );
        // Drop the sender before the engine tries to join this idle test worker.
        let _keep_worker = keep_worker;
        let selected = |project: &str| LatchedPre {
            name: "mix".into(),
            instance_id: "pre-shared".into(),
            project_dir: project.into(),
            pre_json: format!("{project}/pre-shared/pre.json").into(),
            daw_session_id: None,
            host_process_id: None,
            readiness: kirin_measure::LatchedPreReadiness::Confirmed,
        };
        engine
            .pair_binding
            .replace_exact("mix".into(), selected("project-a"));
        engine
            .record_sm
            .try_enter_record_started_at_clock_transaction(License::Os, 1, None, "take")
            .unwrap();
        let generation = engine.record_sm.generation();
        engine
            .record_sm
            .mark_record_display_measure_started(generation);
        engine.record_sm.publish_record_display_delta(
            generation,
            DeltaResult {
                lufs: Some(2.0),
                ..DeltaResult::default()
            },
            Some(kirin_measure::RecordDisplayPair {
                project_hash: "project-a".into(),
                pre_instance_id: "pre-shared".into(),
                binding_generation: engine.pair_binding.generation(),
            }),
        );
        engine.record_sm.exit_record();
        engine.record_sm.finalize_record_display(
            generation,
            Some(SessionSummary {
                lufs_i: Some(-14.0),
                ..SessionSummary::default()
            }),
        );
        let read = || {
            let mut out = std::mem::MaybeUninit::uninit();
            assert!(unsafe {
                kirin_hypha_poll_record_display(
                    std::ptr::from_ref(&engine).cast_mut(),
                    out.as_mut_ptr(),
                )
            });
            unsafe { out.assume_init() }
        };
        assert_eq!(read().pair_matches_current, 1);
        engine
            .pair_binding
            .replace_exact("mix".into(), selected("project-b"));
        let moved = read();
        assert_eq!(moved.pair_matches_current, 0);
        assert_eq!(moved.session.lufs_i, -14.0);
        engine
            .pair_binding
            .replace_exact("mix".into(), selected("project-a"));
        assert_eq!(read().pair_matches_current, 0);
    }

    #[test]
    fn wav_binding_status_is_scoped_to_the_closed_generation() {
        assert_eq!(
            unsafe { kirin_hypha_record_wav_binding_status(std::ptr::null()) },
            -1
        );
        let engine = KirinHyphaEngine::new(
            48_000,
            kirin_measure::channel_layout::ChannelLayout::stereo(),
        );
        assert_eq!(unsafe { kirin_hypha_record_wav_binding_status(&engine) }, 0);
        engine.record_sm.set_record_wav_binding_pending(0, true);
        assert_eq!(unsafe { kirin_hypha_record_wav_binding_status(&engine) }, 1);
        engine
            .record_sm
            .try_enter_record_started_at_clock_transaction(License::Os, 1, None, "session-a")
            .unwrap();
        let generation = engine.record_sm.generation();
        engine.record_sm.exit_record();
        engine
            .record_sm
            .set_record_wav_binding_pending(generation, true);
        assert_eq!(unsafe { kirin_hypha_record_wav_binding_status(&engine) }, 1);
        engine
            .record_sm
            .try_enter_record_started_at_clock_transaction(License::Os, 2, None, "session-b")
            .unwrap();
        assert_eq!(unsafe { kirin_hypha_record_wav_binding_status(&engine) }, 0);
    }
}

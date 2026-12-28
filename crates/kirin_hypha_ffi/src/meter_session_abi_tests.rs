use super::channel_abi::CHANNEL_ROLE_NONE_ABI;
use super::meter_session_ffi::{
    kirin_hypha_clear_meter_peak_clip_holds, kirin_hypha_reset_meter_session,
};
use super::*;
use kirin_measure::channel_layout::{ChannelLayout, MAX_ABI_CHANNELS};
use kirin_measure::BalanceState;

#[path = "meter_session_mapping_tests.rs"]
mod mapping;

#[test]
fn lra_readiness_never_presents_an_early_finite_value_as_ready() {
    let mut snapshot = MeterSessionSnapshot {
        layout: ChannelLayout::stereo(),
        measurement_epoch: 1,
        generation: 1,
        state: MeterSessionState::Active,
        sample_rate: 48_000,
        active_frames: 48_000 * 59,
        run_max_lufs_s: None,
        continuous_observed_frames: 0,
        observed_frames: 48_000 * 59,
        current: MeasureResult::default(),
        max_lufs_m: Some(-11.0),
        maximum: MeasureResult::default(),
        summary: SessionSummary {
            lufs_i: Some(-14.0),
            lra: Some(0.0),
            max_true_peak: Some(-1.0),
            layout: None,
        },
        plr: Some(13.0),
        song_psr: None,
        stop_tail: Default::default(),
        stereo: kirin_measure::StereoMeterSnapshot {
            channels: 2,
            sample_peak_dbfs: [None; MAX_ABI_CHANNELS],
            sample_peak_hold_dbfs: [None; MAX_ABI_CHANNELS],
            true_peak_dbtp: [None; MAX_ABI_CHANNELS],
            true_peak_full_400ms: false,
            instant_true_peak_dbtp: [None; MAX_ABI_CHANNELS],
            max_true_peak_dbtp: [None; MAX_ABI_CHANNELS],
            vu_dbfs: [None; MAX_ABI_CHANNELS],
            clip_events: [0; MAX_ABI_CHANNELS],
            clip_latched: [false; MAX_ABI_CHANNELS],
            balance_db: None,
            balance_state: BalanceState::Unavailable,
            correlation: None,
            field_density: [0; STEREO_FIELD_BINS],
            field_observation_count: 0,
            mono_sum_db: [None; kirin_measure::mono_sum::MONO_SUM_BAND_COUNT],
            mono_sum_approximate_below_hz: 0.0,
        },
    };
    assert_eq!(lra_readiness(&snapshot).0, KIRIN_LRA_WARMING);
    snapshot.active_frames = 48_000 * 60;
    assert_eq!(lra_readiness(&snapshot).0, KIRIN_LRA_READY);
    snapshot.summary.lra = None;
    assert_eq!(lra_readiness(&snapshot).0, KIRIN_LRA_UNAVAILABLE);
    snapshot.state = MeterSessionState::Empty;
    assert_eq!(lra_readiness(&snapshot).0, KIRIN_LRA_UNAVAILABLE);
}

#[test]
fn observatory_delta_requires_active_freshness_even_when_stale_values_are_finite() {
    let mut delta = KirinDelta {
        mode: KIRIN_DELTA_MODE_ACTIVE,
        lufs: 1.0,
        true_peak: f64::NAN,
        crest: f64::NAN,
        psr: f64::NAN,
        n_prime_total: f64::NAN,
        sharpness: f64::NAN,
        lufs_s: f64::NAN,
        psb_bark: [f64::NAN; 20],
    };
    assert!(delta_has_finite_fact(&delta));
    delta.mode = delta_mode_to_abi(&DeltaMode::Stale);
    assert!(!delta_has_finite_fact(&delta));
}

#[test]
fn observatory_frame_keeps_reason_generation_and_identity_with_the_delta() {
    let mut engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    // This exercises an active comparison rejection. A stopped, unbound engine must instead
    // report NoPair from the local selection owner, independently of an old IO rejection.
    engine.set_signal_state(KIRIN_SIGNAL_STATE_ACTIVE);
    *engine.delta_result.lock().unwrap() = DeltaResult {
        mode: DeltaMode::LayoutMismatch,
        comparison: kirin_measure::ComparisonSnapshot {
            state: kirin_measure::ComparisonState::Rejected,
            reason: kirin_measure::ComparisonReason::LayoutMismatch,
            generation: 12,
            identity: 0x1234,
        },
        ..Default::default()
    };
    let mut frame: KirinObservatoryFrame = unsafe { std::mem::zeroed() };
    assert!(unsafe { kirin_hypha_poll_observatory_frame(&mut engine, &mut frame) });
    assert_eq!(frame.version, abi_contract::KIRIN_OBSERVATORY_FRAME_VERSION);
    assert_eq!(frame.comparison_state, KIRIN_COMPARISON_STATE_REJECTED);
    assert_eq!(
        frame.comparison_reason,
        KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH
    );
    assert_eq!(frame.comparison_generation, 12);
    assert_ne!(frame.comparison_identity, 0);
    assert_eq!(frame.delta.mode, 5);
    assert_eq!(frame.delta_available, 0);
}

#[test]
fn null_meter_session_calls_fail_closed_without_touching_output() {
    let mut frame: KirinObservatoryFrame = unsafe { std::mem::zeroed() };
    frame.version = 41;
    assert!(!unsafe { kirin_hypha_poll_observatory_frame(std::ptr::null_mut(), &mut frame) });
    assert_eq!(frame.version, 41);
    let mut out = KirinMeterSession {
        generation: 41,
        active_frames: 0,
        observed_frames: 0,
        sample_rate: 0,
        state: 0,
        reserved: [0; 3],
        lufs_m: 0.0,
        lufs_s: 0.0,
        lufs_i: 0.0,
        lra: 0.0,
        true_peak: 0.0,
        max_true_peak: 0.0,
        plr: 0.0,
        channels: 0,
        balance_state: 0,
        channel_clip_latched: [0; MAX_ABI_CHANNELS],
        stereo_reserved: [0; 6],
        sample_peak_dbfs: [0.0; MAX_ABI_CHANNELS],
        sample_peak_hold_dbfs: [0.0; MAX_ABI_CHANNELS],
        channel_true_peak_dbtp: [0.0; MAX_ABI_CHANNELS],
        channel_max_true_peak_dbtp: [0.0; MAX_ABI_CHANNELS],
        clip_events: [0; MAX_ABI_CHANNELS],
        balance_db: 0.0,
        correlation: 0.0,
        field_size: 0,
        field_observation_count: 0,
        field_reserved: [0; 6],
        field_density: [0; KIRIN_STEREO_FIELD_BINS],
        max_lufs_m: 0.0,
        channel_vu_dbfs: [0.0; MAX_ABI_CHANNELS],
        channel_instant_true_peak_dbtp: [0.0; MAX_ABI_CHANNELS],
        mono_sum_band_count: 0,
        mono_sum_reserved: [0; 3],
        mono_sum_approximate_below_hz: 0.0,
        mono_sum_db: [f32::NAN; KIRIN_MONO_SUM_BAND_COUNT],
        channel_positions: [CHANNEL_ROLE_NONE_ABI; MAX_ABI_CHANNELS],
        layout_id: 0,
        layout_reserved: [0; 7],
        measurement_epoch: 0,
        song_psr: 0.0,
        tail_clip_events: [0; MAX_ABI_CHANNELS],
        run_extras: [KirinMeterRunExtra {
            run_id: 0,
            true_peak_dbtp: 0.0,
            clip_events: [0; MAX_ABI_CHANNELS],
        }; KIRIN_METER_RUN_EXTRAS],
    };
    assert!(!unsafe { kirin_hypha_poll_meter_session(std::ptr::null_mut(), &mut out) });
    let mut history_count = 41_u32;
    assert!(!unsafe {
        kirin_hypha_poll_meter_history(
            std::ptr::null_mut(),
            KIRIN_METER_HISTORY_10_HZ,
            std::ptr::null_mut(),
            0,
            &mut history_count,
        )
    });
    assert_eq!(history_count, 41);
    assert!(!unsafe {
        kirin_hypha_poll_meter_history_decimated(
            std::ptr::null_mut(),
            KIRIN_METER_HISTORY_10_HZ,
            300,
            std::ptr::null_mut(),
            0,
            &mut history_count,
        )
    });
    assert_eq!(history_count, 41);
    assert!(!unsafe {
        kirin_hypha_poll_meter_delta_history(
            std::ptr::null_mut(),
            KIRIN_METER_HISTORY_10_HZ,
            std::ptr::null_mut(),
            0,
            &mut history_count,
        )
    });
    assert_eq!(history_count, 41);
    assert!(!unsafe { kirin_hypha_reset_meter_session(std::ptr::null_mut()) });
    assert!(!unsafe { kirin_hypha_clear_meter_peak_clip_holds(std::ptr::null_mut()) });
    assert_eq!(out.generation, 41);
}

#[test]
fn meter_poll_reads_completed_publication_while_live_session_is_locked() {
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    let live_session = engine.meter_session.as_ref().unwrap();
    let _live_guard = live_session.lock().unwrap();

    let published = engine.poll_meter_session().unwrap();

    assert_eq!(published.state, MeterSessionState::Empty);
    assert_eq!(published.sample_rate, 48_000);
    assert_eq!(published.active_frames, 0);
}

#[test]
fn delta_history_abi_is_post_only_and_empty_is_a_valid_fact() {
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    assert!(engine
        .poll_meter_delta_history(MeterHistoryResolution::Hz10, 10)
        .is_none());
    *engine.write_role.lock().unwrap() = Some(PluginDataRole::Pre);
    assert!(engine
        .poll_meter_delta_history(MeterHistoryResolution::Hz10, 10)
        .is_none());
    *engine.write_role.lock().unwrap() = Some(PluginDataRole::Post);
    assert_eq!(
        engine
            .poll_meter_delta_history(MeterHistoryResolution::Hz10, 10)
            .unwrap(),
        Vec::<MeterHistoryEntry>::new()
    );
    let mut count = 41_u32;
    assert!(unsafe {
        kirin_hypha_poll_meter_delta_history(
            std::ptr::from_ref(&engine).cast_mut(),
            KIRIN_METER_HISTORY_10_HZ,
            std::ptr::null_mut(),
            0,
            &mut count,
        )
    });
    assert_eq!(count, 0);
}

#[test]
fn live_measure_worker_advances_pauses_and_resets_independent_session() {
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    engine.set_signal_state(KIRIN_SIGNAL_STATE_ACTIVE);
    let mut samples = Vec::with_capacity(48_000 * 2);
    for frame in 0..48_000 {
        let sample = (2.0 * std::f32::consts::PI * 1_000.0 * frame as f32 / 48_000.0).sin() * 1.1;
        samples.extend_from_slice(&[sample, sample]);
    }
    for (index, chunk) in samples.chunks(480 * 2).enumerate() {
        let deadline = std::time::Instant::now() + Duration::from_secs(30);
        loop {
            engine.note_capture_window(
                true,
                (index * 480) as i64,
                480,
                CaptureClockSource::ProjectTimeline,
            );
            if engine.push_samples_transaction(chunk, 2) {
                break;
            }
            assert!(std::time::Instant::now() < deadline);
            std::thread::sleep(Duration::from_millis(1));
        }
    }

    let deadline = std::time::Instant::now() + Duration::from_secs(30);
    let active = loop {
        if let Some(snapshot) = engine
            .poll_meter_session()
            .filter(|snapshot| snapshot.active_frames == 48_000)
        {
            break snapshot;
        }
        assert!(std::time::Instant::now() < deadline);
        std::thread::sleep(Duration::from_millis(5));
    };
    assert_eq!(active.state, MeterSessionState::Active);
    assert_eq!(active.observed_frames, 48_000);
    assert!(active.current.lufs_m.is_some());
    assert!(active.summary.lufs_i.is_some());
    assert_eq!(active.stereo.channels, 2);
    assert!(active.stereo.sample_peak_dbfs[..2]
        .iter()
        .all(Option::is_some));
    assert!(active.stereo.sample_peak_dbfs[2..]
        .iter()
        .all(Option::is_none));
    assert!(active.stereo.sample_peak_hold_dbfs[..2]
        .iter()
        .all(Option::is_some));
    assert!(active.stereo.sample_peak_hold_dbfs[2..]
        .iter()
        .all(Option::is_none));
    assert!(active.stereo.true_peak_dbtp[..2]
        .iter()
        .all(Option::is_some));
    assert!(active.stereo.true_peak_dbtp[2..]
        .iter()
        .all(Option::is_none));
    assert!(active.stereo.max_true_peak_dbtp[..2]
        .iter()
        .all(Option::is_some));
    assert!(active.stereo.max_true_peak_dbtp[2..]
        .iter()
        .all(Option::is_none));
    assert!(active.stereo.clip_events[..2]
        .iter()
        .all(|count| *count > 0));
    assert!(active.stereo.clip_events[2..]
        .iter()
        .all(|count| *count == 0));
    assert_eq!(active.stereo.clip_latched[..2], [true, true]);
    assert!(active.stereo.clip_latched[2..]
        .iter()
        .all(|latched| !latched));
    assert!(active.stereo.correlation.is_none());
    let history = engine
        .poll_meter_history(MeterHistoryResolution::Hz10, 20)
        .unwrap();
    assert_eq!(history.len(), 10);
    assert_eq!(history[0].last_timeline_endpoint_samples, Some(4_800));
    assert_eq!(history[9].last_timeline_endpoint_samples, Some(48_000));
    let one_second = engine
        .poll_meter_history(MeterHistoryResolution::Hz1, 20)
        .unwrap();
    assert_eq!(one_second.len(), 1);
    assert_eq!(one_second[0].observation_count, 10);

    assert!(unsafe {
        kirin_hypha_clear_meter_peak_clip_holds(std::ptr::from_ref(&engine).cast_mut())
    });
    let cleared = engine.poll_meter_session().unwrap();
    assert_eq!(cleared.generation, active.generation);
    assert_eq!(cleared.active_frames, active.active_frames);
    assert_eq!(cleared.observed_frames, active.observed_frames);
    assert_eq!(cleared.summary.lufs_i, active.summary.lufs_i);
    assert_eq!(cleared.summary.lra, active.summary.lra);
    assert_eq!(cleared.summary.max_true_peak, active.summary.max_true_peak);
    assert_eq!(cleared.stereo.clip_events, active.stereo.clip_events);
    assert!(cleared.stereo.clip_latched.iter().all(|latched| !latched));
    assert!(cleared
        .stereo
        .max_true_peak_dbtp
        .iter()
        .all(Option::is_none));
    let mut ffi_cleared: KirinMeterSession = unsafe { std::mem::zeroed() };
    assert!(unsafe {
        kirin_hypha_poll_meter_session(std::ptr::from_ref(&engine).cast_mut(), &mut ffi_cleared)
    });
    assert_eq!(ffi_cleared.clip_events[..2], active.stereo.clip_events[..2]);
    assert_eq!(ffi_cleared.channel_clip_latched[..2], [0, 0]);

    let mut ffi_entries: Vec<std::mem::MaybeUninit<KirinMeterHistoryEntry>> =
        std::iter::repeat_with(std::mem::MaybeUninit::uninit)
            .take(12)
            .collect();
    let mut ffi_count = 0_u32;
    assert!(unsafe {
        kirin_hypha_poll_meter_history(
            std::ptr::from_ref(&engine).cast_mut(),
            KIRIN_METER_HISTORY_10_HZ,
            ffi_entries.as_mut_ptr().cast(),
            12,
            &mut ffi_count,
        )
    });
    assert_eq!(ffi_count, 10);
    let ffi_last = unsafe { ffi_entries[9].assume_init_ref() };
    assert_eq!(ffi_last.resolution, KIRIN_METER_HISTORY_10_HZ);
    assert_eq!(ffi_last.last_timeline_endpoint_samples, 48_000);

    ffi_count = 77;
    assert!(!unsafe {
        kirin_hypha_poll_meter_history(
            std::ptr::from_ref(&engine).cast_mut(),
            99,
            ffi_entries.as_mut_ptr().cast(),
            12,
            &mut ffi_count,
        )
    });
    assert_eq!(ffi_count, 77);

    engine.set_signal_state(KIRIN_SIGNAL_STATE_INACTIVE);
    let deadline = std::time::Instant::now() + Duration::from_secs(30);
    loop {
        if engine
            .poll_meter_session()
            .is_some_and(|snapshot| snapshot.state == MeterSessionState::Paused)
        {
            break;
        }
        assert!(std::time::Instant::now() < deadline);
        std::thread::sleep(Duration::from_millis(5));
    }
    while !engine.reset_meter_session() {
        assert!(std::time::Instant::now() < deadline);
        std::thread::yield_now();
    }
    let reset = engine.poll_meter_session().unwrap();
    assert_eq!(reset.state, MeterSessionState::Empty);
    assert_eq!(reset.generation, active.generation + 1);
    assert_eq!(reset.active_frames, 0);
}

// One test spans every link from audio to the C struct. It lives in its own file so this one
// stays inside the source line budget.
#[path = "meter_session_chain_tests.rs"]
mod chain;

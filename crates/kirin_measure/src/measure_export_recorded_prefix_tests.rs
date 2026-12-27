#[test]
fn recorded_sync_prefix_does_not_redefine_the_measured_body() {
    use crate::measure_probe_signal::{Probe, ProbePlan, SYNC_FRAMES};
    let source = Source::Signal;
    let mut plan = Plan {
        id: "pilot-sine".into(),
        signal: Some(SignalKind::Sine),
        seed: None,
        levels_dbfs: vec![-18.0],
        frequencies_hz: vec![1_000.0],
        step_frames: vec![],
        sync_prefix: Some(SyncPrefix {
            frames: SYNC_FRAMES,
            peak_dbfs: -60.0,
        }),
        duration_samples: 960,
        repeats: 3,
        delay_samples: None,
        calibration_id: None,
    };
    let restored: Plan = serde_json::from_slice(&serde_json::to_vec(&plan).unwrap()).unwrap();
    assert!(valid_capture_plan(source, &restored, 48_000, 128));
    let table = ProbePlan {
        rate_hz: 48_000,
        seed: 0,
        sync_peak_dbfs: restored.sync_prefix.map(|prefix| prefix.peak_dbfs),
        probe: Probe::Sine {
            hz: 1000.0,
            frames: 960,
            peak_dbfs: -18.0,
        },
    }
    .build_offline()
    .unwrap();
    assert_eq!(
        restored.sync_prefix.unwrap().frames as usize,
        table.sync_frames()
    );
    assert_eq!(
        restored.duration_samples as usize,
        table.samples().len() - table.sync_frames()
    );
    assert_eq!(
        restored.recorded_capture_frames(),
        Some(table.samples().len() as u64)
    );
    plan.sync_prefix.as_mut().unwrap().frames -= 1;
    assert!(!valid_capture_plan(source, &plan, 48_000, 128));
    plan.sync_prefix.as_mut().unwrap().frames = SYNC_FRAMES;
    plan.duration_samples = u64::MAX;
    assert!(!valid_capture_plan(source, &plan, 48_000, 128));
    plan.duration_samples = 960;
    plan.signal = None;
    assert!(!valid_capture_plan(
        Source::Sound {
            start_sample: 0,
            end_sample_exclusive: 960
        },
        &plan,
        48_000,
        128
    ));
}

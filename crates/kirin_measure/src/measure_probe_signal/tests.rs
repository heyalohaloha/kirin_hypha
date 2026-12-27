use super::*;

fn assert_peak(samples: &[f32], expect_db: f64) {
    let peak = samples.iter().map(|s| s.abs() as f64).fold(0.0, f64::max);
    let db = 20.0 * peak.log10();
    assert!((db - expect_db).abs() <= 0.001, "{db} != {expect_db}");
}

#[test]
fn pre_and_post_regenerate_identical_bits_for_every_source_kind() {
    for rate_hz in [44_100, 48_000, 192_000] {
        let a = LevelStep {
            frames: 480,
            peak_dbfs: -30.0,
        };
        let b = LevelStep {
            frames: 480,
            peak_dbfs: -6.0,
        };
        let steps = [a, b, a];
        let probes = [
            Probe::Sine {
                hz: 1000.0,
                frames: 970,
                peak_dbfs: -18.0,
            },
            Probe::Steps {
                hz: 1000.0,
                steps: &steps,
            },
            Probe::Sweep { peak_dbfs: -18.0 },
            Probe::Pink {
                frames: rate_hz * 4,
                peak_dbfs: -24.0,
            },
        ];
        for probe in probes {
            let plan = ProbePlan {
                rate_hz,
                seed: 0,
                sync_peak_dbfs: Some(-60.0),
                probe,
            };
            let pre = plan.build_offline().unwrap();
            let post = plan.build_offline().unwrap();
            assert_eq!(pre.sync_frames(), SYNC_FRAMES as usize);
            assert_eq!(pre.samples().len(), post.samples().len());
            assert!(pre
                .samples()
                .iter()
                .zip(post.samples())
                .all(|(a, b)| a.to_bits() == b.to_bits()));
            assert_peak(&pre.samples()[..pre.sync_frames()], -60.0);
            let body = &pre.samples()[pre.sync_frames()..];
            match probe {
                Probe::Steps { .. } => {
                    assert_peak(&body[..480], -30.0);
                    assert_peak(&body[480..960], -6.0);
                    assert_peak(&body[960..], -30.0);
                }
                Probe::Sine { peak_dbfs, .. }
                | Probe::Sweep { peak_dbfs }
                | Probe::Pink { peak_dbfs, .. } => assert_peak(body, peak_dbfs),
            }
            if matches!(probe, Probe::Sweep { .. }) {
                assert_eq!(body.len(), RESPONSE_FRAMES as usize);
                assert_eq!(body[0], 0.0);
                assert_eq!(body[body.len() - 1], 0.0);
            }
        }
    }
}

#[test]
fn noise_seed_changes_only_the_seeded_body() {
    let plan = ProbePlan {
        rate_hz: 48_000,
        seed: 1,
        sync_peak_dbfs: Some(-60.0),
        probe: Probe::Pink {
            frames: 400,
            peak_dbfs: -18.0,
        },
    };
    let a = plan.build_offline().unwrap();
    let b = ProbePlan { seed: 2, ..plan }.build_offline().unwrap();
    assert_eq!(
        &a.samples()[..a.sync_frames()],
        &b.samples()[..b.sync_frames()]
    );
    assert_ne!(
        &a.samples()[a.sync_frames()..],
        &b.samples()[b.sync_frames()..]
    );
}

#[test]
fn invalid_plans_do_not_return_a_partial_table() {
    let plan = ProbePlan {
        rate_hz: 48_000,
        seed: 1,
        sync_peak_dbfs: None,
        probe: Probe::Sine {
            hz: 1000.0,
            frames: 960,
            peak_dbfs: -18.0,
        },
    };
    assert_eq!(
        ProbePlan { rate_hz: 0, ..plan }
            .build_offline()
            .unwrap_err(),
        ProbeError::InvalidRate
    );
    assert_eq!(
        ProbePlan {
            sync_peak_dbfs: Some(f64::NAN),
            ..plan
        }
        .build_offline()
        .unwrap_err(),
        ProbeError::InvalidLevel
    );
    assert_eq!(
        ProbePlan {
            probe: Probe::Sine {
                hz: 48_000.0,
                frames: 960,
                peak_dbfs: -18.0
            },
            ..plan
        }
        .build_offline()
        .unwrap_err(),
        ProbeError::InvalidFrequency
    );
    assert_eq!(
        ProbePlan {
            probe: Probe::Pink {
                frames: u32::MAX,
                peak_dbfs: -18.0
            },
            ..plan
        }
        .build_offline()
        .unwrap_err(),
        ProbeError::InvalidFrames
    );
}

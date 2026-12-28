// Test-only, explicitly opted-in fixtures for the fixed Kirin OS reader.
// No native host, app launch, hardware, or live project is exercised here.
fn n900_fixture_dir() -> Option<std::path::PathBuf> {
    std::env::var_os("KIRIN_HYPHA_TEST_OS_ROUNDTRIP_DIR").map(Into::into)
}

fn n900_save_fixture(dir: &std::path::Path, name: &str, bytes: &[u8]) {
    use std::io::Write;
    std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(dir.join(name))
        .unwrap()
        .write_all(bytes)
        .unwrap();
}

// The saved file names the DAW as Kirin OS shows it, not its executable.
fn saved_name(executable: &str) -> &str {
    match executable {
        "Cubase16" => "Cubase 16",
        "Live" => "Ableton Live",
        "BitwigPluginHost-ARM64-NEON" => "Bitwig Studio",
        "ProTools.exe" => "Pro Tools",
        "reaper.exe" => "REAPER",
        "Studio Pro.exe" => "Studio Pro",
        "Sonar.exe" => "Cakewalk Sonar",
        same => same,
    }
}

#[test]
fn n900_portable_post_fixture_matrix() {
    use super::super::kirin_hypha_measure_display_owner_service;
    use kirin_measure::measure_completed_document::{CompletedLocalMeasurement, CompletedRepeat};
    use kirin_measure::measure_export::{Basis, Metric as LocalMetric};

    unsafe extern "C" fn record_v1(p: *mut c_void, a: *const u8, n: usize) -> u8 {
        std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            let out = unsafe { &mut *p.cast::<Vec<u8>>() };
            out.extend_from_slice(unsafe { std::slice::from_raw_parts(a, n) });
            1
        }))
        .unwrap_or(0)
    }

    for (name, host, os, wrapper) in [
        ("mac", "Logic Pro", "macos", Wrapper::Au),
        ("win", "Cubase16", "windows", Wrapper::Vst3),
        ("mac-vst3", "Studio Pro", "macos", Wrapper::Vst3),
        ("mac-reaper", "REAPER", "macos", Wrapper::Vst3),
        ("mac-live", "Live", "macos", Wrapper::Vst3),
        (
            "mac-bitwig",
            "BitwigPluginHost-ARM64-NEON",
            "macos",
            Wrapper::Vst3,
        ),
        ("mac-aax", "Pro Tools", "macos", Wrapper::Aax),
        ("win-aax", "ProTools.exe", "windows", Wrapper::Aax),
        ("win-reaper", "reaper.exe", "windows", Wrapper::Vst3),
        ("win-studio", "Studio Pro.exe", "windows", Wrapper::Vst3),
        ("win-sonar", "Sonar.exe", "windows", Wrapper::Vst3),
    ] {
        unsafe {
            let p = create();
            assert!(!p.is_null());
            let tag = b"TEST ONLY OS roundtrip";
            let mut out = Output::default();
            kirin_hypha_auto_begin(p, 8, tag.as_ptr(), tag.len());
            assert_eq!(
                kirin_hypha_auto_accept(
                    p,
                    packet_for_origin(
                        host,
                        os,
                        wrapper,
                        if name == "win-sonar" {
                            "2026.10"
                        } else {
                            "fixture-version"
                        },
                    ),
                    8,
                    2,
                    29,
                    91,
                    2,
                    4,
                    0
                ),
                1
            );
            assert_eq!(kirin_hypha_auto_curves_begin(p, 8, 1), 1);
            let token = kirin_hypha_auto_seal(p, 8, 1);
            assert_ne!(token, 0);
            let request = kirin_hypha_measure_file_prepare(p, token);
            assert_ne!(request, 0);
            assert_eq!(
                kirin_hypha_measure_auto_write(
                    p,
                    request,
                    Some(record),
                    std::ptr::from_mut(&mut out).cast()
                ),
                1
            );
            let doc: serde_json::Value = serde_json::from_slice(&out.0).unwrap();
            assert_eq!(doc["schema"], "hypha.auto.v2", "{name}");
            assert_eq!(doc["context"]["host"], saved_name(host), "{name}");
            assert_eq!(
                doc["stopped"], true,
                "{name}: partial fixture is not a completed journey"
            );
            assert!(!out.1.is_empty(), "{name}: no CSV bytes");
            assert_eq!(
                kirin_hypha_measure_auto_write(
                    p,
                    request,
                    Some(record),
                    std::ptr::from_mut(&mut out).cast()
                ),
                0,
                "{name}: same save request must not write a second copy"
            );
            if let Some(dir) = n900_fixture_dir() {
                n900_save_fixture(&dir, &format!("{name}-auto.hyphameasure"), &out.0);
                n900_save_fixture(&dir, &format!("{name}-auto.csv"), &out.1);
            }
            destroy(p);

            for (mode, source, expected) in [
                (
                    1,
                    Source::Sound {
                        start_sample: -9600,
                        end_sample_exclusive: 9600,
                    },
                    "sound",
                ),
                (2, Source::Signal, "signal"),
            ] {
                let p = create();
                assert!(!p.is_null());
                let is_signal = mode == 2;
                let context = MeasureRunContext {
                    project_hash: "test-project".into(),
                    pre_instance_id: "test-pre".into(),
                    post_instance_id: "test-post".into(),
                    wrapper,
                    sample_rate_hz: 48_000,
                    buffer_frames: 256,
                    source,
                    plan: Plan {
                        id: if is_signal {
                            "test-sweep"
                        } else {
                            "sound-lufs-m"
                        }
                        .into(),
                        signal: is_signal.then_some(SignalKind::Sweep),
                        seed: None,
                        levels_dbfs: if is_signal { vec![-60.0] } else { vec![] },
                        frequencies_hz: if is_signal {
                            vec![100., 1000., 5000.]
                        } else {
                            vec![]
                        },
                        step_frames: vec![],
                        sync_prefix: None,
                        duration_samples: 19_200,
                        repeats: 1,
                        delay_samples: None,
                        calibration_id: None,
                    },
                };
                let metric = |id: &str, unit: &str, value: Option<f64>| LocalMetric {
                    id: id.into(),
                    unit: unit.into(),
                    value,
                    basis: Basis::Raw,
                    spread: None,
                    evidence: None,
                    curve: vec![],
                    state: if value.is_some() {
                        MeasureState::Measured
                    } else {
                        MeasureState::NotMeasured
                    },
                };
                let results = if is_signal {
                    vec![
                        metric("gain", "dB", Some(-6.0)),
                        metric("phase", "deg", None),
                    ]
                } else {
                    vec![
                        metric("pre_lufs_m", "LUFS", Some(-23.0)),
                        metric("post_lufs_m", "LUFS", Some(-29.0)),
                        metric("delta_lu", "LU", Some(-6.0)),
                    ]
                };
                let completion = (*p)
                    .begin_local_result(context.clone(), std::num::NonZeroU32::new(1).unwrap())
                    .unwrap();
                assert_eq!(kirin_hypha_measure_file_presentation_for_mode(p, mode), 0);
                completion
                    .complete(CompletedLocalMeasurement {
                        observed_context: context,
                        observed_points: 1,
                        observed_repeats: vec![CompletedRepeat {
                            capture_id: id(31),
                            frames: 19_200,
                        }],
                        measured_at_unix_ms: 1_700_000_000_001,
                        hypha_version: "1.1.60".into(),
                        os: os.into(),
                        daw: host.into(),
                        pair_name: "TEST ONLY PRE/POST".into(),
                        condition_name: "TEST ONLY neutral".into(),
                        results,
                    })
                    .unwrap();
                kirin_hypha_measure_display_owner_service(p);
                assert_eq!(
                    kirin_hypha_measure_file_presentation_for_mode(
                        p,
                        if is_signal { 1 } else { 2 }
                    ),
                    0
                );
                let token = kirin_hypha_measure_file_presentation_for_mode(p, mode);
                assert_ne!(token, 0);
                let request = kirin_hypha_measure_file_prepare(p, token);
                assert_ne!(request, 0);
                let mut bytes = Vec::<u8>::new();
                let ptr = std::ptr::from_mut(&mut bytes).cast();
                assert_eq!(
                    kirin_hypha_measure_file_write(p, request, Some(record_v1), ptr),
                    1
                );
                assert_eq!(
                    kirin_hypha_measure_file_write(p, request, Some(record_v1), ptr),
                    0
                );
                let doc: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
                assert_eq!(doc["source"]["mode"], expected, "{name}");
                assert_eq!(doc["daw"], saved_name(host), "{name}");
                if let Some(dir) = n900_fixture_dir() {
                    n900_save_fixture(&dir, &format!("{name}-{expected}.hyphameasure"), &bytes);
                }
                destroy(p);
            }
        }
    }
}

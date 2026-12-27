//! Local-only complete EBU Loudness Test Set v05 gate.
//!
//! The licensed EBU WAVs stay outside this repository. The test verifies the immutable archive,
//! decodes all 70 WAVs, exercises the Hypha `MeasureEngine`, checks every Tech 3341/3342 minimum
//! requirement represented by the archive, and records the four alignment/reference files.
//!
//! Run with:
//! `KIRIN_EBU_TEST_SET_ZIP=/absolute/path/to/ebu-loudness-test-set-v05.zip \
//!  cargo test -p kirin_measure --test ebu_v05_reference -- --ignored --nocapture`

#[path = "support/ebu_v05.rs"]
mod support;

use std::path::Path;

use support::{fmt, Measurement};

const LUFS_TOLERANCE: f64 = 0.1;
const LRA_TOLERANCE: f64 = 1.0;
const WRAPPER_TOLERANCE: f64 = 0.000_001;

#[test]
#[ignore = "requires separately supplied EBU Loudness Test Set v05 archive"]
fn stopped_tp_official_3341_19_20_all_tail_offsets() {
    let archive = support::archive_path();
    assert_eq!(support::archive_sha256(&archive), support::ARCHIVE_SHA256);
    for (case, nominal) in [(19, 3.0), (20, 0.0)] {
        support::stop_tp_offset_case(
            &archive,
            &format!("seq-3341-{case}-24bit.wav.wav"),
            nominal,
            true,
        );
    }
}

#[test]
#[ignore = "requires separately supplied EBU Loudness Test Set v05 archive"]
fn stopped_tp_official_3341_other_cases_near_tail_boundaries() {
    let archive = support::archive_path();
    assert_eq!(support::archive_sha256(&archive), support::ARCHIVE_SHA256);
    // Compare actual cutoffs against the independent full-prefix path. Only the
    // full-length file is scored against the official acceptance range.
    for (case, nominal) in [
        (15, -6.0),
        (16, -6.0),
        (17, -6.0),
        (18, -6.0),
        (21, 0.0),
        (22, 0.0),
        (23, 0.0),
    ] {
        support::stop_tp_offset_case(
            &archive,
            &format!("seq-3341-{case}-24bit.wav.wav"),
            nominal,
            false,
        );
    }
}

fn close(actual: Option<f64>, expected: f64, tolerance: f64) -> bool {
    actual.is_some_and(|actual| (actual - expected).abs() <= tolerance + f64::EPSILON)
}

fn gate_status(actual: Option<f64>, within: bool) -> &'static str {
    match actual {
        Some(value) if value.is_finite() => {
            if within {
                "WITHIN"
            } else {
                "OUTSIDE"
            }
        }
        _ => "NO_NUMERIC_VALUE",
    }
}

fn gate_receipt(name: &str, metric: &str, actual: Option<f64>, min: f64, max: f64, within: bool) {
    let sample_kind = match metric {
        "reference I" => "REFERENCE_ONLY",
        "alignment I" => "ALIGNMENT_ASSET",
        "Stopped Meter Session LRA" => "ENGINE_STOP",
        _ => "ENGINE",
    };
    let value = actual
        .filter(|x| x.is_finite())
        .map(|x| format!("{x:.12}"))
        .unwrap_or_else(|| "NA".to_string());
    println!(
        "EBU_V05_GATE\t{sample_kind}\t{name}\t{metric}\t{value}\t{min:.12}\t{max:.12}\t{}",
        gate_status(actual, within)
    );
}

#[test]
fn missing_metric_is_not_a_zero_or_outside_tolerance() {
    assert_eq!(gate_status(None, false), "NO_NUMERIC_VALUE");
    assert_eq!(gate_status(Some(f64::NAN), false), "NO_NUMERIC_VALUE");
    assert_eq!(gate_status(Some(-23.0), true), "WITHIN");
    assert_eq!(gate_status(Some(-24.0), false), "OUTSIDE");
}

fn record_check(
    failures: &mut Vec<String>,
    name: &str,
    metric: &str,
    actual: Option<f64>,
    expected: f64,
    tolerance: f64,
) {
    let within = close(actual, expected, tolerance);
    gate_receipt(
        name,
        metric,
        actual,
        expected - tolerance,
        expected + tolerance,
        within,
    );
    if !within {
        failures.push(format!(
            "{name}: {metric}={} expected {expected:.3} ±{tolerance:.3}",
            fmt(actual)
        ));
    }
}

fn record_range(
    failures: &mut Vec<String>,
    name: &str,
    metric: &str,
    actual: Option<f64>,
    minimum: f64,
    maximum: f64,
) {
    let within = actual.is_some_and(|actual| actual >= minimum && actual <= maximum);
    gate_receipt(name, metric, actual, minimum, maximum, within);
    if !within {
        failures.push(format!(
            "{name}: {metric}={} expected [{minimum:.3}, {maximum:.3}]",
            fmt(actual)
        ));
    }
}

include!("ebu/wrapper_parity.rs");

fn print_row(measurement: &Measurement) {
    println!(
        "EBU_V05\t{}\t{}ch\t{}Hz\t{:.3}s\tM={}\tS={}\tI={}\tLRA={}\tMaxTP={}\tpending_frames={}",
        measurement.name,
        measurement.channels,
        measurement.sample_rate,
        measurement.source_frames as f64 / measurement.sample_rate as f64,
        fmt(measurement.last_m()),
        fmt(measurement.last_s()),
        fmt(measurement.hypha.lufs_i),
        fmt(measurement.hypha.lra),
        fmt(measurement.hypha.max_true_peak),
        measurement.source_frames - measurement.observed_frames,
    );
}

fn measure_checked(archive: &Path, name: &str, failures: &mut Vec<String>) -> Measurement {
    let measurement = support::measure(archive, name);
    check_wrapper_parity(failures, &measurement);
    print_row(&measurement);
    measurement
}

#[test]
#[ignore = "requires separately supplied EBU Loudness Test Set v05 archive"]
fn all_70_wavs_pass_tech3341_tech3342_and_hypha_wrapper() {
    let archive = support::archive_path();
    assert_eq!(support::archive_sha256(&archive), support::ARCHIVE_SHA256);
    let actual_names = support::archive_wav_names(&archive);
    let expected_names = support::expected_wav_names();
    assert_eq!(
        actual_names.len(),
        70,
        "the v05 archive must contain 70 WAVs"
    );
    assert_eq!(actual_names, expected_names, "the 70-WAV manifest changed");

    let mut failures = Vec::new();

    for (name, expected) in [
        ("1kHz Sine -20 LUFS-16bit.wav", -20.0),
        ("1kHz Sine -26 LUFS-16bit.wav", -26.0),
        ("1kHz Sine -40 LUFS-16bit.wav", -40.0),
        (
            "EBU-reference_listening_signal_pinknoise_500Hz_2kHz_R128.wav",
            -23.0,
        ),
    ] {
        let measured = measure_checked(&archive, name, &mut failures);
        record_check(
            &mut failures,
            name,
            "alignment I",
            measured.hypha.lufs_i,
            expected,
            LUFS_TOLERANCE,
        );
    }

    for (case, name, expected) in [
        (1, "seq-3341-1-16bit.wav", -23.0),
        (2, "seq-3341-2-16bit.wav", -33.0),
    ] {
        let measured = measure_checked(&archive, name, &mut failures);
        record_check(
            &mut failures,
            name,
            "I",
            measured.hypha.lufs_i,
            expected,
            LUFS_TOLERANCE,
        );
        for point in measured.points.iter().skip(10) {
            record_check(
                &mut failures,
                name,
                &format!("M at {:.1}s (case {case})", point.frames as f64 / 48_000.0),
                point.lufs_m,
                expected,
                LUFS_TOLERANCE,
            );
        }
        for point in measured.points.iter().skip(29) {
            record_check(
                &mut failures,
                name,
                &format!("S at {:.1}s (case {case})", point.frames as f64 / 48_000.0),
                point.lufs_s,
                expected,
                LUFS_TOLERANCE,
            );
        }
    }

    for (name, expected) in [
        ("seq-3341-3-16bit-v02.wav", -23.0),
        ("seq-3341-4-16bit-v02.wav", -23.0),
        ("seq-3341-5-16bit-v02.wav", -23.0),
        ("seq-3341-7_seq-3342-5-24bit.wav", -23.0),
        ("seq-3341-2011-8_seq-3342-6-24bit-v02.wav", -23.0),
    ] {
        let measured = measure_checked(&archive, name, &mut failures);
        record_check(
            &mut failures,
            name,
            "I",
            measured.hypha.lufs_i,
            expected,
            LUFS_TOLERANCE,
        );
    }

    // The plug-ins accept no surround bus while surround is held back (INV-S33), so the 5.0 and
    // 5.1 assets are checked against the pinned ebur128 reference only, not the Hypha engine.
    for name in [
        "seq-3341-6-5channels-16bit.wav",
        "seq-3341-6-6channels-WAVEEX-16bit.wav",
    ] {
        record_check(
            &mut failures,
            name,
            "reference I",
            support::reference_integrated(&archive, name),
            -23.0,
            LUFS_TOLERANCE,
        );
    }

    let case_9 = measure_checked(&archive, "seq-3341-9-24bit.wav", &mut failures);
    for point in case_9.points.iter().skip(29) {
        record_check(
            &mut failures,
            &case_9.name,
            &format!("S at {:.1}s", point.frames as f64 / 48_000.0),
            point.lufs_s,
            -23.0,
            LUFS_TOLERANCE,
        );
    }

    for index in 1..=20 {
        let name = format!("seq-3341-10-{index}-24bit.wav");
        let measured = measure_checked(&archive, &name, &mut failures);
        record_check(
            &mut failures,
            &name,
            "Max S",
            measured.max_s(),
            -23.0,
            LUFS_TOLERANCE,
        );
    }

    let case_11 = measure_checked(&archive, "seq-3341-11-24bit.wav", &mut failures);
    for segment in 0..20 {
        record_check(
            &mut failures,
            &case_11.name,
            &format!("segment {} Max S", segment + 1),
            case_11.segment_max_s(segment),
            -38.0 + segment as f64,
            LUFS_TOLERANCE,
        );
    }

    let case_12 = measure_checked(&archive, "seq-3341-12-24bit.wav", &mut failures);
    for point in case_12.points.iter().skip(10) {
        record_check(
            &mut failures,
            &case_12.name,
            &format!("M at {:.1}s", point.frames as f64 / 48_000.0),
            point.lufs_m,
            -23.0,
            LUFS_TOLERANCE,
        );
    }

    for index in 1..=20 {
        let name = format!(
            "seq-3341-13-{index}-24bit.wav{}",
            if index > 2 { ".wav" } else { "" }
        );
        let measured = measure_checked(&archive, &name, &mut failures);
        record_check(
            &mut failures,
            &name,
            "Max M",
            measured.max_m(),
            -23.0,
            LUFS_TOLERANCE,
        );
    }

    let case_14 = measure_checked(&archive, "seq-3341-14-24bit.wav.wav", &mut failures);
    for segment in 0..20 {
        record_check(
            &mut failures,
            &case_14.name,
            &format!("segment {} Max M", segment + 1),
            case_14.segment_max_m(segment),
            -38.0 + segment as f64,
            LUFS_TOLERANCE,
        );
    }

    for case in 15..=23 {
        let name = format!("seq-3341-{case}-24bit.wav.wav");
        let expected = match case {
            15..=18 => -6.0,
            19 => 3.0,
            20..=23 => 0.0,
            _ => unreachable!(),
        };
        let measured = measure_checked(&archive, &name, &mut failures);
        record_range(
            &mut failures,
            &name,
            "Max TP",
            measured.hypha.max_true_peak,
            expected - 0.4,
            expected + 0.2,
        );
    }

    for (name, expected) in [
        ("seq-3342-1-16bit.wav", 10.0),
        ("seq-3342-2-16bit.wav", 5.0),
        ("seq-3342-3-16bit.wav", 20.0),
        ("seq-3342-4-16bit.wav", 15.0),
        ("seq-3341-7_seq-3342-5-24bit.wav", 5.0),
        ("seq-3341-2011-8_seq-3342-6-24bit-v02.wav", 15.0),
    ] {
        let measured = measure_checked(&archive, name, &mut failures);
        record_check(
            &mut failures,
            name,
            "LRA",
            measured.hypha.lra,
            expected,
            LRA_TOLERANCE,
        );
    }

    let stopped = support::stopped_lra_case_3342_1(&archive);
    assert_eq!(stopped.session.active_frames, 1_920_000);
    assert_eq!(stopped.processed_frames, 1_920_000);
    assert_eq!(stopped.pending_frames, 0);
    record_check(
        &mut failures,
        "seq-3342-1-16bit.wav",
        "Stopped Meter Session LRA",
        stopped.session.summary.lra,
        10.0,
        LRA_TOLERANCE,
    );

    assert!(
        failures.is_empty(),
        "EBU v05 failures ({}):\n{}",
        failures.len(),
        failures.join("\n")
    );
    println!("EBU_V05_GATE_COMPLETE\t70 pinned assets\tincludes reference-only and alignment rows; not a host-UI result");
}

include!("ebu/stopped_multicase_checks.rs");

/// The FFI keeps LRA back until 60 s (N1838), so the shorter Tech 3342 signals are checked
/// here, before it hides them, against the Path2 limits.
#[test]
#[ignore = "requires separately supplied EBU Loudness Test Set v05 archive"]
fn stopped_meter_session_lra_before_the_ffi_hold_is_within_tech3342() {
    let archive = support::archive_path();
    assert_eq!(support::archive_sha256(&archive), support::ARCHIVE_SHA256);
    let mut failures = Vec::new();
    let mut checked = 0;
    for row in include_str!("fixtures/path2_full22.tsv").lines() {
        let field: Vec<&str> = row.split('\t').collect();
        if field.get(1) != Some(&"LRA") {
            continue;
        }
        let (frames, result) = support::stopped_lra_case(&archive, field[0]);
        assert_eq!(result.session.active_frames, frames);
        assert_eq!(result.processed_frames, frames);
        assert_eq!(result.pending_frames, 0);
        record_range(
            &mut failures,
            field[0],
            "Stopped Meter Session LRA",
            result.session.summary.lra,
            field[2].parse().unwrap(),
            field[3].parse().unwrap(),
        );
        checked += 1;
    }
    assert_eq!(checked, 6, "every official LRA row is read");
    assert!(failures.is_empty(), "{}", failures.join("\n"));
}

// Engineering unit check only, not a Crest requirement in EBU Tech 3341/3342.
// fs/4 at a 45° phase has a constant absolute sample value but a larger
// reconstructed True Peak. Crest compares sample peak with the same 400 ms RMS.
#[test]
fn level_crest_is_sample_peak_over_unweighted_rms_not_dbtp() {
    use kirin_measure::{channel_layout::ChannelLayout, MeasureEngine};
    let mut engine = MeasureEngine::new(48_000, ChannelLayout::stereo()).unwrap();
    let waveform = [0.25_f64, 0.25, -0.25, -0.25];
    let mut last = None;
    for _ in 0..10 {
        let chunk: Vec<f64> = (0..4_800).flat_map(|n| [waveform[n % 4]; 2]).collect();
        last = engine.push(&chunk);
    }
    let fact = last.expect("settled full analysis observation");
    assert!(fact.crest.expect("Crest from measured window").abs() < 1e-9);
    let sample_peak_db = 20.0 * 0.25_f64.log10();
    assert!(fact.true_peak.expect("recent true peak") > sample_peak_db + 1.0);
}

// Synthetic LEVEL controls, deliberately separate from the official archive.
#[test]
fn level_six_rates_and_layouts_keep_crest_and_silence_separate() {
    use kirin_measure::{channel_layout::ChannelLayout, MeasureEngine};
    for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for channels in [1_usize, 2] {
            let layout = if channels == 1 {
                ChannelLayout::mono()
            } else {
                ChannelLayout::stereo()
            };
            let mut engine = MeasureEngine::new(rate, layout).unwrap();
            let samples = rate as usize / 10 * channels;
            let mut last = None;
            for _ in 0..10 {
                last = engine.push(&vec![0.0; samples]);
            }
            let quiet = last
                .take()
                .expect("silent observation still reaches the meter");
            assert!(quiet.lufs_m.is_none() || quiet.lufs_m.is_some_and(|v| v == f64::NEG_INFINITY));
            assert!(quiet.crest.is_none(), "silence is not measured crest");
            engine.reset();
            let osc = [0.25_f64, 0.25, -0.25, -0.25];
            let hold = if rate > 96_000 { 4 } else { 1 }; // fs/4 stays below 24 kHz (BS.1770-6)
            let chunk: Vec<f64> = (0..samples).map(|i| osc[i / channels / hold % 4]).collect();
            for _ in 0..10 {
                last = engine.push(&chunk);
            }
            let measured = last.expect("settled full observation");
            assert!(measured.crest.expect("finite measured crest").abs() <= 0.2);
        }
    }
}

const MEASUREMENT_INGRESS_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/PluginProcessorMeasurementIngress.cpp"
));
const OPTIONAL_ANALYSIS_CLOCK_RS: &str = source_fixture!(include_str!(
    "../../crates/kirin_hypha_ffi/src/optional_analysis_clock.rs"
));

#[test]
fn process_block_calls_only_rt_safe_ffi_surface() {
    let mut calls = BTreeSet::new();
    for (source, signature) in [
        (
            PLUGIN_PROCESSOR_CPP,
            "void KirinHyphaProcessorBase::processBlock",
        ),
        (AUDITION_OUTPUT_CPP, PROCESS_COMPARISON_SIGNATURE),
        (
            source_fixture!(include_str!(
                "../../juce_shell/src/live_compare/W5WatchLane.h"
            )),
            "void finishW5Post (",
        ),
        (
            source_fixture!(include_str!(
                "../../juce_shell/src/live_compare/W5CallbackFacts.h"
            )),
            "inline KirinW5PreInterval proveW5Post (",
        ),
        (
            MEASUREMENT_INGRESS_CPP,
            "bool KirinHyphaProcessorBase::feedMeasurementInput",
        ),
        (
            MEASUREMENT_INGRESS_CPP,
            "void KirinHyphaProcessorBase::pushPairedAnalysis",
        ),
    ] {
        calls.extend(ffi_calls(&function_body(source, signature)));
    }
    let expected = BTreeSet::from(
        [
            "kirin_hypha_get_signal_state",
            "kirin_hypha_is_recording",
            "kirin_hypha_note_capture_window",
            "kirin_hypha_note_capture_loop_wrap",
            "kirin_hypha_note_transport_block",
            "kirin_hypha_note_record_window",
            "kirin_hypha_note_oversized_drop",
            "kirin_hypha_push_samples",
            "kirin_hypha_push_w5",
            "kirin_hypha_w5_admits",
            "kirin_hypha_w5_covers_pre",
            "kirin_hypha_set_signal_state",
            "kirin_hypha_push_paired_analysis",
            // B-11483 fast VU: fixed-size atomic load/store only (HN 182 RT review).
            "kirin_hypha_watch_vu_wanted",
            "kirin_hypha_watch_vu_publish",
            "kirin_hypha_watch_vu_publish_batch",
        ]
        .map(str::to_string),
    );
    assert_eq!(calls, expected);
    let batch = function_body(
        source_fixture!(include_str!(
            "../../crates/kirin_hypha_ffi/src/watch_fast_vu_ffi.rs"
        )),
        "pub unsafe extern \"C\" fn kirin_hypha_watch_vu_publish_batch",
    );
    assert!(batch.contains("1..=8") && batch.contains("publish_live_vu_batch"));
    let publisher = function_body(
        source_fixture!(include_str!(
            "../../crates/kirin_measure/src/watch_link/display.rs"
        )),
        "pub fn publish_live_vu_batch",
    );
    for forbidden in ["Vec::", "Box::", ".lock(", "std::fs", "sleep(", "wait("] {
        assert!(
            !batch.contains(forbidden) && !publisher.contains(forbidden),
            "{forbidden}"
        );
    }
}

#[test]
fn aax_analysis_callees_are_rt_safe_and_consume_original_input_after_timing() {
    for (source, signature) in [
        (
            MEASUREMENT_INGRESS_CPP,
            "bool KirinHyphaProcessorBase::feedMeasurementInput",
        ),
        (
            MEASUREMENT_INGRESS_CPP,
            "void KirinHyphaProcessorBase::pushPairedAnalysis",
        ),
        (
            source_fixture!(include_str!(
                "../../crates/kirin_hypha_ffi/src/w5_watch_ffi.rs"
            )),
            "pub unsafe extern \"C\" fn kirin_hypha_push_w5",
        ),
        (
            source_fixture!(include_str!(
                "../../crates/kirin_hypha_ffi/src/w5_binding_ffi.rs"
            )),
            "pub unsafe extern \"C\" fn kirin_hypha_w5_admits",
        ),
        (
            source_fixture!(include_str!(
                "../../crates/kirin_hypha_ffi/src/w5_binding_ffi.rs"
            )),
            "pub unsafe extern \"C\" fn kirin_hypha_w5_covers_pre",
        ),
        (
            source_fixture!(include_str!("../../crates/kirin_measure/src/w5_watch.rs")),
            "pub fn covers(",
        ),
        (
            OPTIONAL_ANALYSIS_CLOCK_RS,
            "pub(super) fn push_optional_analysis",
        ),
        (
            OPTIONAL_ANALYSIS_CLOCK_RS,
            "pub unsafe extern \"C\" fn kirin_hypha_push_paired_analysis",
        ),
    ] {
        let body = function_body(source, signature);
        for forbidden in [
            "std::fs",
            "StoragePaths",
            "File::",
            ".lock(",
            ".try_lock(",
            "Vec::",
            "Box::",
            "String::",
            "format!",
            "thread::",
            "spawn",
            "sleep",
            "join",
            "getArrayOfWritePointers",
            "setSample (",
        ] {
            assert!(
                !body.contains(forbidden),
                "{signature} must not contain {forbidden}"
            );
        }
    }
    let callback = function_body(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processBlock",
    );
    assert!(
        callback.find("feedMeasurementInput (").unwrap()
            < callback.find(PROCESS_COMPARISON_CALL).unwrap()
    );
    assert!(
        callback.find(PROCESS_COMPARISON_CALL).unwrap()
            < callback.rfind("pushPairedAnalysis (").unwrap()
    );
    let late = function_body(
        MEASUREMENT_INGRESS_CPP,
        "void KirinHyphaProcessorBase::pushPairedAnalysis",
    );
    assert!(late.contains("interleaveScratch.data()"));
    assert!(!late.contains("kirin_hypha_push_samples"));
    let ffi = function_body(
        OPTIONAL_ANALYSIS_CLOCK_RS,
        "pub unsafe extern \"C\" fn kirin_hypha_push_paired_analysis",
    );
    assert!(ffi.contains("frames.swap(0"));
    assert!(ffi.contains("staged != num_frames"));
    assert!(!ffi.contains("write_role"));
}

#[test]
fn w5_watch_pcm_reservation_keeps_copy_before_proof_and_release() {
    fn ordered(source: &str, marks: &[&str]) {
        let mut tail = source;
        for mark in marks {
            let at = tail
                .find(mark)
                .unwrap_or_else(|| panic!("missing ordered {mark}"));
            tail = &tail[at + mark.len()..];
        }
    }
    let callback = function_body(FFI_AUDIO_PUSH_RS, "fn push_audio_with_watch(");
    let watch = callback
        .split_once(".with_watch_and_w5_from_audio(")
        .expect("current Watch producer has both PCM and optional sideband")
        .1;
    ordered(
        watch,
        &[
            "producer.slots() < interleaved.len()",
            "with_watch_reservation(producer, interleaved,",
            "admit_clock();",
            ".admit_watch_samples(interleaved.len() as u64)",
            "watch.finish(",
        ],
    );
    let reserve = function_body(
        source_fixture!(include_str!("../../crates/kirin_measure/src/w5_watch.rs")),
        "pub fn with_watch_reservation(",
    );
    ordered(
        &reserve,
        &[
            "producer.write_chunk_uninit(samples.len())",
            "dst.write(*src)",
            "finish(&mut commit)",
            "commit.publish()",
        ],
    );
    let release = function_body(
        source_fixture!(include_str!(
            "../../juce_shell/src/live_compare/W5WatchLane.h"
        )),
        "void finish (W5CallbackFacts* facts, const KirinW5MeterReceipt* receipt, BeforePcm",
    );
    ordered(
        &release,
        &[
            "supply (release.context, receipt)",
            "beforePcm (admitted)",
            "flush()",
        ],
    );
}

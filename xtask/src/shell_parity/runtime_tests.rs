#[test]
fn localized_juce_menus_use_the_native_text_font() {
    // The menu look lives in the shared popup header; the editor only names it.
    let font = between(
        KIRIN_POPUP_MENU_H,
        "juce::Font getPopupMenuFont() override",
        "};",
    );
    assert!(font.contains("return nativeTextFont (presentation::forOutput ("));
    assert!(font.contains("typography::TextRole::menu"));
    assert!(!KIRIN_POPUP_MENU_H.contains("monoFont"));
    assert!(
        PLUGIN_EDITOR_H.contains("using PairMenuLookAndFeel = hypha::kirin_popup::LookAndFeel;")
    );
    assert!(!PLUGIN_EDITOR_H.contains("getPopupMenuFont"));
    assert!(!PLUGIN_EDITOR_H.contains("return hypha::monoFont ("));
}

#[test]
fn juce_offline_lifecycle_does_not_stop_record() {
    let prepare = cpp_body(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::prepareToPlay",
    );
    assert!(
        !prepare.contains("maybeAutoStopOnOfflineEnd")
            && !prepare.contains("offlineAutoStop")
            && !prepare.contains("kirin_hypha_stop"),
        "prepareToPlay must not translate Offline->Realtime lifecycle edges into Stop"
    );
    assert!(
        !PLUGIN_PROCESSOR_CPP.contains("KIRIN_HYPHA_OFFLINE_AUTOSTOP"),
        "env-gated offline auto-stop must not remain as a hidden third Stop path"
    );
    assert!(
        !PLUGIN_PROCESSOR_CPP.contains("offlineRenderedSamples")
            && !PLUGIN_PROCESSOR_CPP.contains("prevNonRealtime")
            && !PLUGIN_PROCESSOR_CPP.contains("offlineJustEnded"),
        "offline-end state must not remain as latent Stop machinery"
    );
    assert_eq!(
        count_occurrences(
            PLUGIN_PROCESSOR_CPP,
            "void KirinHyphaProcessorBase::stopPair()"
        ),
        1,
        "POST Stop authority must stay isolated in the explicit stopPair entry point"
    );
    assert_eq!(
        count_occurrences(PLUGIN_PROCESSOR_CPP, "kirin_hypha_stop (hyphaHandle);"),
        1,
        "kirin_hypha_stop must only be called by the explicit stopPair entry point"
    );
    assert!(
        PLUGIN_EDITOR_CPP.contains(
            "observatoryView.onStop = [this] { dropWaitingRequests(); processorRef.stopPair(); };"
        ),
        "manual POST Stop must remain the UI path into stopPair"
    );
    assert!(between(
        PLUGIN_EDITOR_CPP,
        "else if (result == 5)",
        "else if (result == 10)"
    )
    .contains("processorRef.stopPair();"));
    assert_eq!(
        count_occurrences(PLUGIN_EDITOR_CPP, "processorRef.stopPair();"),
        2,
        "only the two explicit user Stop controls may call stopPair"
    );
}

#[test]
fn juce_record_silent_offline_buffers_are_pushed_for_record_timeline() {
    let body = between(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processBlock",
        "juce::AudioProcessorEditor* KirinHyphaProcessorBase::createEditor",
    );

    assert!(
        body.contains("shouldCaptureBufferForMeasurement"),
        "processBlock must separate display signal state from Record capture eligibility"
    );
    assert!(
        body.contains("const bool nonRealtimeMode = isNonRealtime();"),
        "processBlock must still observe the host non-realtime/offline mode"
    );
    assert!(
            body.contains("shouldCaptureBufferForMeasurement (stateCode")
                && body.contains("positionChanged,\n                                                                  nonRealtimeMode"),
            "offline mode must still feed Record capture eligibility"
        );
    assert!(
        body.contains("kirin_hypha_note_record_window")
            && body.contains("clockStartSamples")
            && body.contains("hasClockEnd")
            && body.contains("clockEndSamples"),
        "offline mode must still be reported to the Record clock"
    );
    assert!(
            body.contains("recordStartWindowLatched")
                && body.contains("recordStartCandidateWindow")
                && body.contains("renderedRecordWindow")
                && body.contains("(recording ? renderedRecordWindow : captureBuffer)"),
            "JUCE Record must not push or render idle pre-start windows before the first valid Record window"
        );
    assert!(
            body.contains("recording,\n                                    renderedRecordWindow,"),
            "JUCE rendered flag passed to FFI must be the strict Record render window, not the broad Watch capture flag"
        );
    assert!(
            !body.contains("getLoopPoints") && !body.contains("ppqStart") && !body.contains("ppqEnd"),
            "JUCE PPQ loop points are not exact WAV/export sample bounds and must not become wav_clock_native"
        );
    assert!(
        body.contains("if (pushBuffer)"),
        "Record silent/offline buffers must be gated through the strict Record push window"
    );
}

#[test]
fn au_transport_omission_uses_only_valid_render_clock_without_arming_on_idle() {
    assert!(JUCE_PLUGIN_CONFIG.contains("KIRIN_HYPHA_AU_CLOCK_PROVENANCE 1"));
    let Some(juce_au_wrapper) = read_juce_au_wrapper() else {
        return;
    };

    assert!(juce_au_wrapper
        .contains("info.setKirinAuUsesHostTransportTimeline (transportTimelineValid);"));
    assert!(juce_au_wrapper.contains("kAudioTimeStampSampleTimeValid"));
    assert!(juce_au_wrapper.contains("sampleTimeIsRepresentable"));
    assert!(juce_au_wrapper.contains("std::numeric_limits<int64_t>::min()"));
    assert!(juce_au_wrapper.contains("std::numeric_limits<int64_t>::max()"));
    assert!(
        juce_au_wrapper.contains("sampleTimeIsRepresentable (audioUnit.lastTimeStamp.mSampleTime)")
    );
    assert!(juce_au_wrapper.contains(
            "else if (renderTimelineValid)\n                setTimeInSamples (audioUnit.lastTimeStamp.mSampleTime);"
        ));

    let body = between(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processBlock",
        "juce::AudioProcessorEditor* KirinHyphaProcessorBase::createEditor",
    );
    let clock = cpp_body(
        PLUGIN_PROCESSOR_CLOCK_CPP,
        "KirinHyphaProcessorBase::readHostProcessClock",
    );
    // B-11157: the f32 callback reuses the clock the f64 product callback already read for the
    // same block, otherwise it reads the host clock itself.
    // [B-12584] the callback passes its block length so a one-sample-low position stays contiguous.
    assert!(
        body.contains("= readHostProcessClock (frames);")
            || body
                .contains("? *signalDoubleClock : readHostProcessClock (buffer.getNumSamples());")
    );
    assert!(clock.contains(
            "wrapperType == juce::AudioProcessor::wrapperType_AudioUnit\n                    && hypha::clock_source_contract::audioUnitV2UsesRenderTimeline ("
        ));
    assert!(!clock.contains("#if JucePlugin_Build_AU && KIRIN_HYPHA_AU_CLOCK_PROVENANCE"));
    assert!(body.contains("KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE"));
    assert!(body.contains(
            "const bool measurementTimelineActive = playing\n                                        || clockSource == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;"
        ));
    assert!(body.contains("&& (stateCode == 1 || playing || nonRealtimeMode || hasClockEnd);"));
    assert!(!body.contains("&& (stateCode == 1 || measurementTimelineActive"));
    assert!(body.contains("feedMeasurementInput (buffer, processClock"));
    let input = source_fixture!(include_str!(
        "../../../juce_shell/src/PluginProcessorMeasurementIngress.cpp"
    ));
    assert!(input.contains("windowNumFrames, clock.clockSource, clock.presentationSource"));
    assert!(input.contains("auxiliary.valid, auxiliary.samples"));
    assert!(
        body.contains("kirin_hypha_note_transport_block (hyphaHandle, measurementTimelineActive")
    );
    // The Session producer, not editor polling, now owns measurement/MAX time (B-705).
    let display = cpp_body(
        PLUGIN_PROCESSOR_METER_CPP,
        "bool KirinHyphaProcessorBase::pollWatchDisplay",
    );
    assert!(display.contains("kirin_hypha_poll_meter_display (hyphaHandle, &out)"));
    assert!(!display.contains("lastMeasurementTimelineActive.load"));
    let ffi = between(
        WATCH_DISPLAY_FFI_RS,
        "fn kirin_hypha_poll_meter_display(",
        "impl KirinHyphaEngine",
    );
    assert!(ffi.contains(".poll_meter_session()"));
    assert!(
        ffi.contains("current: to_c_result(&snapshot.current)")
            && ffi.contains("maximum: to_c_result(&snapshot.maximum)")
    );
}

#[test]
fn post_io_receives_host_observation_not_the_measurement_timeline() {
    let clock = cpp_body(
        PLUGIN_PROCESSOR_CLOCK_CPP,
        "KirinHyphaProcessorBase::readHostProcessClock",
    );
    assert_ordinary_post_transport(clock);
    let bypass = cpp_body(
        PLUGIN_PROCESSOR_CPP,
        "KirinHyphaProcessorBase::fenceDirectHostBypass",
    );
    assert!(bypass.contains("kirin_hypha_note_post_transport (hyphaHandle, false, false);"));
    let io = source_fixture!(include_str!(
        "../../../crates/kirin_hypha_ffi/src/post_write_runtime.rs"
    ));
    assert!(io.contains("let is_playing = Arc::clone(&self.post_transport_busy_or_unknown);"));
    assert!(io.contains("Arc::clone(&is_playing),"));
}

#[test]
fn juce_prealloc_absorbs_large_offline_blocks_without_audio_thread_realloc() {
    let geometry = source_fixture!(include_str!(
        "../../../juce_shell/src/HyphaHostBlockGeometry.h"
    ));
    assert!(
            geometry.contains("constexpr int kOversizeHeadroomFrames = 262144;")
                && geometry.contains(
                    "return declaredFrames > kOversizeHeadroomFrames ? declaredFrames : kOversizeHeadroomFrames;"
                ),
            "JUCE shell should absorb large offline-render blocks before falling back to oversized_drop"
        );

    let prepare = cpp_body(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::prepareToPlay",
    );
    assert!(prepare.contains("prepareEngineForHost (sampleRate, samplesPerBlock);"));
    let engine = cpp_body(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::prepareEngineForHost",
    );
    assert!(
        engine.contains("hypha::preparedHostBlockFrames (samplesPerBlock)")
            && engine.contains("prepareIngressScratch (interleaveScratch,")
            && engine.contains("interleaveScratch.swap (staged->interleaved)")
            && engine.contains("scratchCapacitySamples = interleaveScratch.size();"),
        "offline block scratch must be allocated once in prepareToPlay, not on the audio thread"
    );

    let process = cpp_body(
        source_fixture!(include_str!(
            "../../../juce_shell/src/ProcessorAudioCallback.h"
        )),
        "void KirinHyphaProcessorBase::processBlock",
    );
    assert!(process.contains("feedMeasurementInput (buffer,"));
    let process = process.to_string()
        + source_fixture!(include_str!(
            "../../../juce_shell/src/PluginProcessorMeasurementIngress.cpp"
        ));
    assert!(
        process.contains("hypha::copyHostMeasurementWindow (")
            && source_fixture!(include_str!(
                "../../../juce_shell/src/HyphaHostMeasurementWindow.h"
            ))
            .contains("frames <= capacity / static_cast<std::size_t> (channels)")
            && process.contains("kirin_hypha_note_oversized_drop")
            && !process.contains("interleaveScratch.assign")
            && !process.contains("interleaveScratch.resize"),
        "processBlock must measure within prealloc capacity and report, not allocate, beyond it"
    );
}

#[test]
fn juce_offline_non_silent_buffers_are_active_before_record_edge() {
    let body = between(
        PLUGIN_PROCESSOR_CPP,
        "uint8_t resolveSignalStateCode",
        "bool shouldCaptureBufferForMeasurement",
    );

    assert!(
        body.contains("bool nonRealtime"),
        "JUCE signal-state resolver must receive the host non-realtime flag"
    );
    assert!(
        body.contains("if (! silent && (recording || playing || nonRealtime))"),
        "non-silent offline bounce buffers must be Active even before PRE observes the Record edge"
    );
}

#[test]
fn juce_watch_silence_continuity_is_isolated_from_record_and_transport_stop() {
    let body = between(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processBlock",
        "juce::AudioProcessorEditor* KirinHyphaProcessorBase::createEditor",
    );

    assert!(body.contains(
        "WatchSilenceGate::eligible (\n            bypassed, recording, measurementTimelineActive)"
    ));
    assert!(body.contains("WatchSilenceGate::sampleTimelineStartsNewPass ("));
    assert!(body.contains("kirin_hypha_get_signal_state (hyphaHandle)"));
    assert!(body.contains("availabilityStartsNewPass ("));
    assert!(body.contains("watchSampleTimelineStartedNewPass || watchAvailabilityBoundary,"));
    assert!(!body.contains("steady_clock::now"));
    assert!(body.contains("const bool stateSilent = silent && ! watchActiveThroughSilence;"));
    assert!(body.contains(
            "resolveSignalStateCode (bypassed, measurementTimelineActive,\n                                                      stateSilent, recording, nonRealtimeMode)"
        ));
    // B-961: while a format change is held the engine is built for the old format, so audio
    // passes through (R-12) but is not fed to a meter that would mislabel it.
    assert!(body.contains(
            "const bool pushBuffer = ! formatHeld && (recording ? renderedRecordWindow : captureBuffer);"
        ));
}

#[test]
fn juce_record_result_is_presented_by_the_observatory_and_capture() {
    let start = PLUGIN_EDITOR_CPP
        .find("void KirinHyphaEditor::updatePost()")
        .expect("updatePost");
    let body = &PLUGIN_EDITOR_CPP[start..];
    assert!(body.contains("const auto recordPhase = refreshRecordPhase();"));
    assert!(PLUGIN_EDITOR_CPP.contains("observatoryView.setRecordDisplay ("));
    assert!(HYPHA_OBSERVATORY_METRICS_CPP.contains("void View::paintRecordDisplay"));
    assert!(!HYPHA_OBSERVATORY_METRICS_CPP.contains("RECORD RESULT"));
    assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains("RECORD RESULT"));
    assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains("RECORD FINALIZING"));
    assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains("Final measurement unavailable"));
    assert!(HYPHA_OBSERVATORY_METRICS_CPP.contains("recordDisplay.pair_matches_current"));
    assert!(HYPHA_OBSERVATORY_METRICS_CPP.contains("session.max_true_peak"));
    assert!(HYPHA_OBSERVATORY_METRICS_CPP.contains("session.lufs_i"));
    assert!(HYPHA_OBSERVATORY_CAPTURE_CPP.contains("frame.recordDisplay = recordDisplay;"));
}

#[test]
fn juce_watch_and_delta_have_one_observatory_path() {
    let source = without_cpp_comments(PLUGIN_EDITOR_CPP);
    let snapshot = cpp_body(&source, "void KirinHyphaEditor::refreshWatchSnapshot()");
    assert!(snapshot.contains("observatoryWatchDisplay = watch;"));
    assert!(snapshot.contains("haveObservatoryWatchDisplay = true;"));
    assert!(PLUGIN_EDITOR_CPP.contains("processorRef.pollWatchDisplay (watch)"));
    assert!(PLUGIN_EDITOR_CPP.contains("observatoryWatchDisplay = watch;"));
    assert!(PLUGIN_EDITOR_CPP.contains("observatoryView.setWatchDisplay ("));
    assert!(
        PLUGIN_EDITOR_CPP.contains("observatoryView.setObservatoryFrame (frame, frameAvailable)")
    );
    for retired in [
        "pollDelta",
        "DisplaySmoother",
        "fillDelta",
        "configureForKind",
    ] {
        assert!(
            !PLUGIN_EDITOR_CPP.contains(retired),
            "retired hidden path: {retired}"
        );
    }
}

#[test]
fn juce_post_led_follows_signal_state_not_retained_history() {
    let start = PLUGIN_EDITOR_CPP
        .find("void KirinHyphaEditor::updatePost()")
        .expect("updatePost");
    let body = &PLUGIN_EDITOR_CPP[start..];

    assert!(
        body.contains("deriveLedState (")
            && body.contains("alive, signal, recording, acknowledged, preset)")
            && !body.contains("watchHeldNormal"),
        "retained history must never relight the inactive live signal LED"
    );
}
#[test]
fn manual_exposes_the_post_spectrum_measurement_boundary() {
    let spectrum = MANUAL_MEASURES
        .split("\n## ")
        .find(|section| section.starts_with("FREQ: Spectrum (on demand)\n"))
        .expect("manual FREQ Spectrum section");
    let spectrum = spectrum.split_whitespace().collect::<Vec<_>>().join(" ");
    for required_fact in [
        "Spectrum runs only while FREQ is open",
        "Δ (POST − PRE)",
        "±24 dB",
        "aperture length",
        "output-presentation sample endpoint",
        "0 to −96 dBFS by default; MENU → Display → FREQ → RANGE sets 60, 90 or 120 dB",
        "Where both spectra are below −96 dBFS",
        "follows the host sample rate",
        "without resampling",
        "`4096 / 48000`",
        "48 kHz remains exactly 4096 samples / 8192 FFT points",
        "44.1, 96, 192, and 384 kHz",
        "same logarithmic band centres `(index + 0.5) / 256`",
        "unobtrusive `~` prefix",
        "averages their power",
        "`(L+R)/2`",
    ] {
        assert!(
            spectrum.contains(required_fact),
            "manual Spectrum contract missing {required_fact}"
        );
    }

    assert!(
        MANUAL_WATCH.starts_with("# Watch: current readings and held values\n"),
        "manual Watch mode page"
    );
    let watch = MANUAL_WATCH;
    let watch = watch.split_whitespace().collect::<Vec<_>>().join(" ");
    assert!(
            watch.contains("Top-level **FREQ** shows signed POST − PRE spectrum")
                && watch.contains("Under **TIME**, TRACK and 2MIX each offer **HISTORY / RUN / SHARP / LIVE**")
                && !watch.contains("**TIME**, DRUM")
                && watch.contains("Only the visible optional analyzer runs")
                // ANALYSIS_SLOT_COUNT (crates/kirin_measure/src/analysis_lease.rs) is 8.
                && watch.contains("up to eight can run at once")
                && watch.contains("When all eight slots are busy, the next view shows ANALYSIS IN USE")
                && watch.contains("starts by itself once a slot frees")
                && !watch.contains("a third identifies the owners")
                && !watch.contains("two POST instances may own slots"),
            "manual Watch mode must connect its grid description to the current FREQ/TIME analysis routes"
        );
}

#[test]
fn manual_keeps_surround_out_of_this_release() {
    let scope = MANUAL_DESIGN
        .split("\n## ")
        .find(|section| section.starts_with("Channel scope\n"))
        .expect("manual Channel scope section");
    let scope = scope.split_whitespace().collect::<Vec<_>>().join(" ");
    for required_fact in [
        "**Surround, including 5.1:** not offered.",
        "This version is mono and stereo only.",
        "Hypha refuses the layout",
        "which is not a 5.1 measurement",
    ] {
        assert!(
            scope.contains(required_fact),
            "manual surround scope missing {required_fact}"
        );
    }
    assert!(
        !scope.contains("LEVEL and TIME measurement only"),
        "manual must not offer the held-back 5.1 mode as available"
    );
}

#[test]
fn manual_exposes_the_post_perceptual_delta_measurement_boundary() {
    let perceptual = MANUAL_MEASURES
        .split("\n## ")
        .find(|section| section.starts_with("TIME / SHARP: Perceptual Δ (on demand)\n"))
        .expect("manual TIME SHARP Perceptual Delta section");
    let perceptual = perceptual.split_whitespace().collect::<Vec<_>>().join(" ");
    for required_fact in [
        "signed Sharpness difference",
        "six seconds",
        "not clipped",
        "±2 acum",
        "no temporal smoothing",
        "retained six-second timeline",
        "curve is repainted at 5 Hz",
        "numbers are held for 500 ms",
        "A true measurement discontinuity starts one clean new run",
        "no missing value is interpolated",
        "non-overlapping 100 ms aperture",
        "published at 10 Hz",
        "output-presentation sample endpoint",
        "**LR** measures L and R independently",
        "`(L+R)/2`",
        "`(L−R)/2`",
        "Spectrum and Sharpness stop each other before starting",
        "Neither changes audio nor rewrites Watch or Record results",
    ] {
        assert!(
            perceptual.contains(required_fact),
            "manual Perceptual Delta contract missing {required_fact}"
        );
    }
}

#[test]
fn juce_release_resources_keeps_engine_alive_without_stop_authority() {
    let body = between(
        PLUGIN_PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::releaseResources()",
        "bool KirinHyphaProcessorBase::isBusesLayoutSupported",
    );

    assert!(
        !body.contains("kirin_hypha_destroy"),
        "releaseResources can be called around offline bounce and must not destroy the engine"
    );
    assert!(
        !body.contains("stopPair()") && !body.contains("kirin_hypha_stop"),
        "releaseResources is host lifecycle, not Record Stop authority"
    );
    assert!(body.contains("offline bounce/freeze"));
}

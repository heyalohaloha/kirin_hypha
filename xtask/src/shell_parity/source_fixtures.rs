// The manual pages the README links to; each test reads the page that now holds its section.
const MANUAL_MEASURES: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../docs/manual/what_it_measures.md"
)));
const MANUAL_WATCH: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../docs/manual/watch.md"
)));
const MANUAL_DESIGN: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../docs/manual/design.md"
)));
const MANUAL_RECORD: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../docs/manual/record.md"
)));
const PLUGIN_EDITOR_CPP: &str = source_fixture!(concat!(
    include_str!("../../../juce_shell/src/PluginEditor.cpp"),
    include_str!("../../../juce_shell/src/PluginEditorFeedback.cpp"),
    include_str!("../../../juce_shell/src/PluginEditorMeter.cpp"),
    include_str!("../../../juce_shell/src/PluginEditorMenu.cpp"),
    include_str!("../../../juce_shell/src/PluginEditorOperations.cpp"),
    include_str!("../../../juce_shell/src/PluginEditorObservatory.cpp"),
    concat!(
        include_str!("../../../juce_shell/src/PluginEditorLifecycle.cpp"),
        include_str!("../../../juce_shell/src/PluginEditorLifecycleWatchPart.h")
    ),
));
const PLUGIN_EDITOR_H: &str = source_fixture!(concat!(
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../juce_shell/src/PluginEditor.h"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../juce_shell/src/PluginEditorSizeNoticeMembers.h"
    ))
));
// The one menu look every editor popup shares (font, static instance, shared options).
const KIRIN_POPUP_MENU_H: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaKirinPopupMenu.h"
)));
const PLUGIN_EDITOR_OBSERVATORY_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/PluginEditorObservatory.cpp"
)));
const PLUGIN_EDITOR_CAPTURE_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/PluginEditorCapture.cpp"
)));
const PLUGIN_PROCESSOR_CPP: &str = source_fixture!(concat!(
    include_str!("../../../juce_shell/src/ProcessorAudioCallback.h"),
    include_str!("../../../juce_shell/src/PluginProcessor.cpp"),
    "\n",
    // B-961: format binding lives in its own translation unit; parity still reads one shell.
    include_str!("../../../juce_shell/src/PluginProcessorFormat.cpp"),
    "\n",
    include_str!("../../../juce_shell/src/PluginProcessorState.cpp"),
    concat!(
        include_str!("../../../juce_shell/src/PluginProcessorService.cpp"),
        include_str!("../../../juce_shell/src/PluginProcessorServiceTimerPart.h")
    )
));
const PLUGIN_PROCESSOR_PAIRING_CPP: &str = source_fixture!(include_str!(
    "../../../juce_shell/src/PluginProcessorPairing.cpp"
));
const PLUGIN_PROCESSOR_METER_CPP: &str = source_fixture!(include_str!(
    "../../../juce_shell/src/PluginProcessorMeter.cpp"
));
const PLUGIN_PROCESSOR_CLOCK_CPP: &str = source_fixture!(include_str!(
    "../../../juce_shell/src/PluginProcessorHostClock.cpp"
));
const WATCH_DISPLAY_FFI_RS: &str = source_fixture!(include_str!(
    "../../../crates/kirin_hypha_ffi/src/watch_display_ffi.rs"
));
const PLUGIN_PROCESSOR_H: &str = source_fixture!(concat!(
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../juce_shell/src/PluginProcessor.h"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../juce_shell/src/PluginProcessorPersistedHostMembers.h"
    ))
));
const JUCE_PLUGIN_CONFIG: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/KirinJucePluginConfig.h"
)));
const JUCE_CMAKE: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/CMakeLists.txt"
)));
const RUST_ARCHIVE_CMAKE: &str =
    source_fixture!(include_str!("../../../juce_shell/cmake/RustArchive.cmake"));
const FFI_HEADER: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../crates/kirin_hypha_ffi/include/kirin_hypha_ffi.h"
)));
const HYPHA_THEME_H: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaTheme.h"
)));
const HYPHA_TYPOGRAPHY_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaTypography.cpp"
)));
const HYPHA_UI_CONTRACT_H: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaUiContract.h"
)));
const HYPHA_OBSERVATORY_VIEW_H: &str = source_fixture!(concat!(
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../juce_shell/src/HyphaObservatoryView.h"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../juce_shell/src/HyphaObservatoryLayoutAccessors.h"
    ))
));
const HYPHA_OBSERVATORY_VIEW_FOOTER_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaObservatoryViewFooter.cpp"
)));
const HYPHA_OBSERVATORY_METRICS_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaObservatoryMetrics.cpp"
)));
const HYPHA_OBSERVATORY_CAPTURE_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/HyphaObservatoryCapture.cpp"
)));
const PRE_DISPLAY_CONTROLLER_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/pre_display/PreDisplayController.cpp"
)));
const PRE_DISPLAY_CONTROLLER_CONNECTION_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/pre_display/PreDisplayControllerConnection.cpp"
)));
const PRE_DISPLAY_REPOSITORY_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/pre_display/PreDisplayRepository.cpp"
)));
const PRE_DISPLAY_PROTOCOL_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/pre_display/PreDisplayProtocol.cpp"
)));
const PRE_DISPLAY_PROTOCOL_TIME_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/pre_display/PreDisplayProtocolTime.cpp"
)));
const PRE_DISPLAY_TRANSPORT_CPP: &str = source_fixture!(include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../juce_shell/src/pre_display/PreDisplayTransport.cpp"
)));

fn assert_ordinary_post_transport(clock: &str) {
    let contract = source_fixture!(include_str!(
        "../../../juce_shell/src/HyphaClockSourceContract.h"
    ));
    assert!(cpp_body(contract, "bool useReportedTransport")
        .contains("return reported && (! vst3 || nativeVst3Transport);"));
    assert!(cpp_body(contract, "bool notifyOrdinaryPostTransport")
        .contains("return reported && ! nonRealtime && ! bypassed;"));
    let body = clock.split_whitespace().collect::<Vec<_>>().join(" ");
    assert!(body.contains(concat!(
        "transportReported = hypha::clock_source_contract::useReportedTransport ( ",
        "transportReported, wrapperType == juce::AudioProcessor::wrapperType_VST3, nativeVst3Transport);"
    )));
    assert!(body.contains(concat!(
        "if (role == Role::Post) kirin_hypha_note_post_transport (hyphaHandle, ",
        "hypha::clock_source_contract::notifyOrdinaryPostTransport ( ",
        "transportReported, isNonRealtime(), bypassParam != nullptr && bypassParam->get()), ",
        "playing || recording);"
    )));
}

fn read_juce_au_wrapper() -> Option<String> {
    let path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join(
        "../juce_shell/JUCE/modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm",
    );
    let mut source = std::fs::read_to_string(path).ok()?.replace("\r\n", "\n");
    if !source.contains("setKirinAuUsesHostTransportTimeline") {
        let patch = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../juce_shell/patches/0004-au-clock-provenance.patch");
        let additions = std::fs::read_to_string(patch)
            .ok()?
            .lines()
            .filter_map(|line| line.strip_prefix('+'))
            .filter(|line| !line.starts_with("++"))
            .collect::<Vec<_>>()
            .join("\n");
        source.push_str(&additions);
    }
    Some(source)
}
fn between<'a>(source: &'a str, start: &str, end: &str) -> &'a str {
    let start_index = source.find(start).expect(start) + start.len();
    let tail = &source[start_index..];
    let end_index = tail.find(end).expect(end);
    &tail[..end_index]
}
fn count_occurrences(source: &str, needle: &str) -> usize {
    source.match_indices(needle).count()
}

// Function scope, independent of the next method's location after a responsibility extraction.
fn cpp_body<'a>(source: &'a str, signature: &str) -> &'a str {
    let tail = &source[source.find(signature).expect(signature)..];
    let open = tail.find('{').expect(signature);
    let mut depth = 0usize;
    for (index, c) in tail[open..].char_indices() {
        match c {
            '{' => depth += 1,
            '}' => {
                depth -= 1;
                if depth == 0 {
                    return &tail[open + 1..open + index];
                }
            }
            _ => {}
        }
    }
    panic!("function body not closed: {signature}");
}

fn without_cpp_comments(source: &str) -> String {
    let mut out = String::with_capacity(source.len());
    let mut chars = source.chars().peekable();
    let mut quote = None;
    while let Some(c) = chars.next() {
        if let Some(q) = quote {
            out.push(c);
            if c == '\\' {
                if let Some(escaped) = chars.next() {
                    out.push(escaped);
                }
            } else if c == q {
                quote = None;
            }
        } else if c == '"' || c == '\'' {
            quote = Some(c);
            out.push(c);
        } else if c == '/' && chars.peek() == Some(&'/') {
            chars.next();
            for next in chars.by_ref() {
                if next == '\n' {
                    out.push('\n');
                    break;
                }
            }
        } else if c == '/' && chars.peek() == Some(&'*') {
            chars.next();
            while let Some(next) = chars.next() {
                if next == '*' && chars.peek() == Some(&'/') {
                    chars.next();
                    break;
                }
            }
            out.push(' ');
        } else {
            out.push(c);
        }
    }
    out
}

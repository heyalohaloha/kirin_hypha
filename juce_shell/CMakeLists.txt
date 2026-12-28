cmake_minimum_required(VERSION 3.22)
if(APPLE)
    # B-092: minimum macOS deployment target for the shipped JUCE bundles (judgment A-1: next
    # Release = JUCE universal AU+VST3). Set BEFORE project() so compiler/SDK detection uses it.
    # Single source of truth: scripts/build_juce_universal.sh and .github/workflows/ci.yml inherit
    # this via a fresh configure (no per-script -D). The Rust staticlib's own per-arch defaults
    # (x86_64 10.12 / aarch64 11.0) are below 12.0, so the linked binary's LC_BUILD_VERSION minos
    # is governed by this value.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")
endif()

# B-114: version は Cargo.toml を単一ソースとする（CMake へのハードコード廃止）。
# crates/hypha_pre/Cargo.toml の [package] version (3 部 semver) を configure 時に抽出し、
# JUCE バンドルの PROJECT_VERSION（= CFBundleShortVersionString 由来）に流す。egui VST3 も同 Cargo
# version（B-109 stamp）なので、出荷4物の版は Cargo.toml 1 箇所で決まる。
file(READ "${CMAKE_CURRENT_LIST_DIR}/../crates/hypha_pre/Cargo.toml" KIRIN_CARGO_TOML)
string(REGEX MATCH "version[ \t]*=[ \t]*\"([0-9]+\\.[0-9]+\\.[0-9]+)\"" _KIRIN_VER_MATCH "${KIRIN_CARGO_TOML}")
if(NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "B-114: failed to parse [package] version from crates/hypha_pre/Cargo.toml")
endif()
project(KirinHypha VERSION ${CMAKE_MATCH_1} LANGUAGES C CXX)
include(cmake/CompilerCache.cmake)

# The Windows SDK exposes min/max as function-like macros unless NOMINMAX is
# defined before any platform header is parsed.  Keep that macro out of every
# product and contract-test translation unit instead of repairing collisions
# one source file at a time.
if(WIN32)
    add_compile_definitions(NOMINMAX=1)
endif()

add_custom_target(HyphaBuildIdentity
    COMMAND ${CMAKE_COMMAND}
        "-DHYPHA_SOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/.."
        "-DHYPHA_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/generated"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/HyphaBuildIdentity.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/generated/HyphaBuildIdentity.h"
    VERBATIM)

if(APPLE)
    # B-082: arch は cache 変数化（FORCE 撤去）。dev は x86_64 単独（既存 build dir / 高速）、
    # 出荷は -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" で universal（scripts/build_juce_universal.sh）。
    set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "Build architectures (set 'x86_64;arm64' for universal ship build)")
endif()

if(WIN32)
    set(_KIRIN_FFI_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/../target/release/kirin_hypha_ffi.lib")
else()
    set(_KIRIN_FFI_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/../target/release/libkirin_hypha_ffi.a")
endif()

# B-082/B-174: リンクする kirin_hypha_ffi staticlib のパス。macOS/Linux は .a、Windows/MSVC は .lib。
# universal macOS 出荷時は lipo 済 universal .a を -DKIRIN_FFI_LIB で渡す。
set(KIRIN_FFI_LIB "${_KIRIN_FFI_DEFAULT}"
    CACHE FILEPATH "Path to the kirin_hypha_ffi staticlib (.a on macOS/Linux, .lib on Windows/MSVC)")

# AAX is disabled unless a separately licensed SDK is supplied from outside this repository.
# The gate runs before format selection so a rejected configuration cannot create a partial AAX
# target. JUCE's SDK registration function is called below after JUCE has defined it.
include(cmake/KirinHyphaAax.cmake)
include(cmake/ObservatoryMaterial.cmake)
include(cmake/HyphaLanguage.cmake)
include(cmake/HyphaShortcuts.cmake)
include(cmake/HyphaSnapshotSources.cmake)
kirin_hypha_configure_aax(KIRIN_HYPHA_AAX_ENABLED)

option(KIRIN_HYPHA_U07Q "Non-distributable U07 qualification only" OFF)
option(KIRIN_HYPHA_STOPPED_EVIDENCE "Non-distributable stopped-pair evidence only" OFF)
include(cmake/RustArchive.cmake)

if(APPLE)
    set(KIRIN_PLUGIN_FORMATS AU VST3)
elseif(WIN32)
    set(KIRIN_PLUGIN_FORMATS VST3)
else()
    set(KIRIN_PLUGIN_FORMATS VST3)
endif()
if(KIRIN_HYPHA_AAX_ENABLED)
    list(APPEND KIRIN_PLUGIN_FORMATS AAX)
endif()

if(MSVC)
    set(KIRIN_FORCE_INCLUDE_ARGS "/FI${CMAKE_CURRENT_LIST_DIR}/src/KirinJucePluginConfig.h")
    set(KIRIN_SOURCE_ENCODING_ARGS /utf-8)
else()
    set(KIRIN_FORCE_INCLUDE_ARGS -include "${CMAKE_CURRENT_LIST_DIR}/src/KirinJucePluginConfig.h")
    set(KIRIN_SOURCE_ENCODING_ARGS)
endif()

if(WIN32)
    set(KIRIN_RUST_NATIVE_LIBS ntdll userenv bcrypt ws2_32 advapi32)
else()
    set(KIRIN_RUST_NATIVE_LIBS)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE 7.0.12 (GPLv3 option), pinned as submodule. Does not touch crates/ or xtask.
add_subdirectory(JUCE)
# All owned targets, including native contracts, read the same UTF-8 source. Without this
# directory setting MSVC may parse Japanese comments as CP932 and swallow a following line.
add_compile_options(${KIRIN_SOURCE_ENCODING_ARGS})
include(cmake/UpdateChecking.cmake)
include(cmake/WindowsPlatform.cmake)
if(KIRIN_HYPHA_AAX_ENABLED)
    juce_set_aax_sdk_path("${KIRIN_HYPHA_AAX_SDK_PATH}")
endif()

# B-054: embed the tracked mycelium background PNG (also used by legacy egui:
# crates/hypha_gui/assets/bg_mycelium.png, 300×200, brightness ~15%) as BinaryData so the
# editor can draw it without a runtime file dependency. Shared by both plugin targets.
#
# Waldenburg Book is commercial Font Software and must never enter this GPL source tree. A release
# owner with the separate Kimera App License supplies the original OTF at configure time. CMake
# copies it only into the ignored build directory and BinaryData embeds it in the application.
set(KIRIN_HYPHA_KIMERA_FONT_FILE "" CACHE FILEPATH
    "Licensed KMR Waldenburg Book OTF (kept outside this GPL repository)")
option(KIRIN_HYPHA_KIMERA_APP_LICENSE_CONFIRMED
    "Confirm that the supplied Kimera file is covered by an App License for Kirin Hypha" OFF)
option(KIRIN_HYPHA_AAX_DISTRIBUTION_BUILD
    "Stamp AAX bundles as distribution candidates independently of optional typography" OFF)

if(APPLE OR WIN32)
    set(_app_default ON)
else()
    set(_app_default OFF)
endif()
option(KIRIN_HYPHA_APP_REF_TRIAL "Build APP comparison into POST; OFF removes it" ${_app_default})
include(cmake/AppProductTargets.cmake)

set(KIRIN_HYPHA_DATA_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/../crates/hypha_gui/assets/bg_mycelium.png
    ${CMAKE_CURRENT_SOURCE_DIR}/../crates/hypha_gui/assets/hybrid_vu_chassis.png
    ${CMAKE_CURRENT_SOURCE_DIR}/../crates/hypha_gui/assets/hybrid_vu_chassis_single.png
    ${CMAKE_CURRENT_SOURCE_DIR}/../crates/hypha_gui/assets/observatory_understory.png)
set(KIRIN_HYPHA_KIMERA_EMBEDDED 0)
if(KIRIN_HYPHA_KIMERA_FONT_FILE)
    if(NOT KIRIN_HYPHA_KIMERA_APP_LICENSE_CONFIRMED)
        message(FATAL_ERROR
            "Kimera font supplied without KIRIN_HYPHA_KIMERA_APP_LICENSE_CONFIRMED=ON")
    endif()
    if(NOT EXISTS "${KIRIN_HYPHA_KIMERA_FONT_FILE}")
        message(FATAL_ERROR "Kimera font file does not exist: ${KIRIN_HYPHA_KIMERA_FONT_FILE}")
    endif()
    set(KIRIN_HYPHA_KIMERA_BUILD_FILE
        "${CMAKE_CURRENT_BINARY_DIR}/licensed-font/KMRWaldenburgBook.otf")
    configure_file("${KIRIN_HYPHA_KIMERA_FONT_FILE}"
                   "${KIRIN_HYPHA_KIMERA_BUILD_FILE}" COPYONLY)
    list(APPEND KIRIN_HYPHA_DATA_SOURCES "${KIRIN_HYPHA_KIMERA_BUILD_FILE}")
    set(KIRIN_HYPHA_KIMERA_EMBEDDED 1)
endif()

juce_add_binary_data(KirinHyphaData SOURCES ${KIRIN_HYPHA_DATA_SOURCES})
target_compile_definitions(KirinHyphaData INTERFACE
    KIRIN_HYPHA_KIMERA_EMBEDDED=${KIRIN_HYPHA_KIMERA_EMBEDDED})
set(KIRIN_HYPHA_WIDGETS_SOURCE src/HyphaWidgets.cpp)
set(KIRIN_REFERENCE_AUDITION_SOURCES


    src/reference_audition/ReferenceAudioPages.cpp
    src/reference_audition/ReferenceAudioPageRender.cpp
    src/reference_audition/ReferenceAuditionController.cpp
    src/reference_audition/ReferenceAuditionGain.cpp
    src/reference_audition/ReferenceAuditionLease.cpp
    src/reference_audition/ReferenceAuditionProtocol.cpp
    src/reference_audition/ReferenceAuditionRepository.cpp
    src/reference_audition/ReferenceCandidatePreparationTransport.cpp
    src/reference_audition/ReferencePresetAdoptionTransport.cpp
    src/reference_audition/ReferencePresetSelectionTransport.cpp
    src/reference_audition/ReferenceRecoveryTransport.cpp
    src/reference_audition/ReferenceRuntimeEventTransport.cpp
    src/reference_audition/ReferenceRuntimeABinding.cpp
    src/reference_audition/ReferenceRuntimeACapture.cpp
    src/reference_audition/ReferenceRuntimeV2Repository.cpp
    src/reference_audition/ReferenceRuntimeRepositoryParsing.cpp
    src/reference_audition/ReferenceLibraryRepository.cpp
    src/reference_audition/ReferenceLibrarySets.cpp
    src/reference_audition/ReferenceLibrarySongs.cpp
    src/reference_audition/ReferenceSourceRanges.cpp
    src/reference_audition/ReferenceLiveWindowLoudness.cpp
    src/reference_audition/ReferenceTrackingGain.cpp
    src/reference_audition/ReferenceKirinSpectrum.cpp
    src/reference_audition/ReferenceDynamicsRange.cpp
    src/reference_audition/ReferenceDynamicsTicks.cpp
    src/reference_audition/ReferenceKirinFingerprint.cpp
    src/reference_audition/ReferenceVersionIdentify.cpp
    src/reference_audition/ReferenceCueMatch.cpp
    src/reference_audition/ReferenceRuntimeV2Tracking.cpp
    src/reference_audition/ReferenceComparisonTracking.cpp
    src/reference_audition/ReferenceRuntimeV2Resume.cpp
    src/reference_audition/ReferenceVersionMountProbe.cpp
    src/reference_audition/ReferenceResumePolicy.cpp
    src/reference_audition/ReferenceLibraryRecovery.cpp
    src/reference_audition/ReferenceRuntimeV2PresetParsing.cpp
    src/reference_audition/ReferenceRuntimeV2Controller.cpp
    src/reference_audition/ReferenceComparisonController.cpp
    src/reference_audition/ReferenceComparisonStartIntent.cpp
    src/reference_audition/ReferenceComparisonPending.cpp
    src/reference_audition/ReferenceComparisonRoles.cpp
    src/reference_audition/ReferenceComparisonRealtime.cpp
    src/reference_audition/ReferenceRuntimeVersionSelection.cpp
    src/reference_audition/ReferenceRuntimeV2Commands.cpp
    src/reference_audition/ReferenceRuntimeV2CandidatePreparation.cpp
    src/reference_audition/ReferenceRuntimeV2Workspace.cpp src/reference_audition/ReferenceRuntimePreparedSelection.cpp
    src/reference_audition/ReferenceRuntimeWorkspacePublication.cpp
    src/reference_audition/ReferenceRuntimeSourcePreparation.cpp
    src/reference_audition/ReferenceRuntimeSongSwitch.cpp
    src/reference_audition/ReferenceRuntimeV2BlindPreparation.cpp
    src/reference_audition/ReferenceRuntimeV2Lifecycle.cpp
    src/reference_audition/ReferenceRuntimeV2Quiet.cpp
    src/reference_audition/ReferenceVReaderSwap.cpp
    src/reference_audition/ReferenceVisualAudio.cpp
    src/reference_audition/ReferenceVisualBinding.cpp
    src/reference_audition/ReferenceVisualObservation.cpp
    src/reference_audition/ReferenceBoardObservation.cpp
    src/reference_audition/ReferenceWatchMeters.cpp
    src/reference_audition/ReferenceWatchBalance.cpp
    src/reference_audition/ReferenceWatchVersion.cpp












    src/reference_audition/ReferenceComparisonBlind.cpp
    src/reference_audition/ReferenceRuntimeV2Events.cpp
    src/reference_audition/ReferenceRuntimeV2Selection.cpp
    src/reference_audition/ReferenceRuntimeV2NormalSelection.cpp
    src/reference_audition/ReferenceRuntimeV2Realtime.cpp
    src/reference_audition/ReferenceRuntimeV2Alignment.cpp
    src/reference_audition/ReferenceContentAlignment.cpp
    src/reference_audition/ReferenceContentCorrelation.cpp
    src/reference_audition/ReferenceProbeAudio.cpp
    src/reference_audition/ReferenceWholeSongPreparation.cpp
    src/reference_audition/ReferenceWholeSongEvents.cpp
    src/reference_audition/ReferenceWholeSongRealtime.cpp
    src/reference_audition/ReferenceRuntimeV2Blind.cpp
    src/reference_audition/ReferenceRuntimeV2BlindLifecycle.cpp
    src/reference_audition/ReferenceRuntimeV2BlindRealtime.cpp
    src/reference_audition/ReferenceRuntimeV2BlindState.cpp
    src/reference_audition/ReferenceRuntimeV2Measurement.cpp
    src/reference_audition/ReferenceRuntimeV2Profile.cpp
    src/reference_audition/ReferenceRuntimeV2Presentation.cpp
    src/reference_audition/ReferenceRuntimeV2Source.cpp
    src/reference_audition/ReferenceRuntimeV2SourceCache.cpp)
include(cmake/ReferenceDeviceReader.cmake)

# B-070: PRE and POST are two plugin targets sharing one role-parameterized base
# (KirinHyphaProcessorBase). They link the same kirin_hypha_ffi staticlib and compile the
# same PluginProcessor.cpp / PluginEditor.cpp; only the per-target PluginMain{PRE,POST}.cpp
# (the createPluginFilter Role) and the AU/VST3 identifiers differ.
# B-094: BUNDLE_ID is the canonical CFBundleIdentifier (com.kirinmastering.hypha.{pre,post})
# matching the published v1.0.0 — set explicitly so it is not the JUCE default com.<company>.<target>.
# AU identity (PLUGIN_MANUFACTURER_CODE Kirn / PLUGIN_CODE Khpr|Khpo / AU_MAIN_TYPE aufx) is unchanged.
function(add_kirin_plugin TARGET CODE PRODUCT DISPLAY_NAME MAIN_SRC BUNDLE_ID)
    set(_KIRIN_AAX_PLUGIN_ARGS)
    if(KIRIN_HYPHA_AAX_ENABLED)
        # Keep the established PRE/POST bundle IDs as the AAX identifiers. B-786 host evidence
        # confirmed that None appears under Other; the SDK has no analyzer/meter category.
        list(APPEND _KIRIN_AAX_PLUGIN_ARGS
            AAX_IDENTIFIER ${BUNDLE_ID}
            AAX_CATEGORY ePlugInCategory_None)
    endif()

    juce_add_plugin(${TARGET}
        PLUGIN_MANUFACTURER_CODE Kirn          # newly assigned (>=1 uppercase)
        PLUGIN_CODE ${CODE}                    # Khpr (PRE) / Khpo (POST); exactly 1 uppercase
        FORMATS ${KIRIN_PLUGIN_FORMATS}
        PRODUCT_NAME ${PRODUCT}                # physical bundle/file name; kept stable for release paths
        PLUGIN_NAME ${DISPLAY_NAME}            # DAW insert display; role-first so truncation keeps PRE/POST
        COMPANY_NAME "Kirin"
        BUNDLE_ID ${BUNDLE_ID}                 # B-094: canonical com.kirinmastering.hypha.{pre,post}
        AU_MAIN_TYPE kAudioUnitType_Effect
        VST3_CATEGORIES Fx Analyzer
        ${_KIRIN_AAX_PLUGIN_ARGS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        # Explicit AU file access plus opt-in update permission (only with a pinned key).
        SUPPRESS_AU_PLIST_RESOURCE_USAGE TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE)

    if(KIRIN_HYPHA_AAX_ENABLED)
        # Hypha is a realtime meter. Offline Bounce still uses the Native component, while an
        # AudioSuite registration would expose a second, destructive/render-selection workflow
        # that has no meaningful meter lifetime. Keep mono/stereo and multi-mono Native support.
        target_compile_definitions(${TARGET}_AAX PRIVATE JucePlugin_AAXDisableAudioSuite=1)
    endif()

    target_sources(${TARGET} PRIVATE
        ${KIRIN_HYPHA_TIME_SNAPSHOT_SOURCES}
        ${KIRIN_HYPHA_ATTACK_V2_SOURCES}
        src/HyphaSnapshotSource.cpp
        src/PluginEditorTimeSnapshots.cpp
        src/PluginEditorDrumSnapshots.cpp
        src/HostExecutableIdentity.cpp
        src/PluginProcessor.cpp src/PluginProcessorPrecision.cpp src/PluginProcessorLifecycle.cpp src/PluginProcessorService.cpp src/HyphaMeasureLocalFileMove.cpp src/PluginProcessorFormat.cpp src/PluginProcessorCandidates.cpp src/HyphaPairPreview.cpp src/PluginProcessorState.cpp src/PluginProcessorIdentity.cpp src/PluginProcessorPairReadback.cpp src/PluginProcessorAudition.cpp src/PluginProcessorPairing.cpp
        src/PluginProcessorLocalBlindTransport.cpp
        src/PluginProcessorContentTiming.cpp
        src/PluginProcessorLiveMatchRequest.cpp
        src/PluginProcessorLiveCompare.cpp
        src/PluginProcessorLiveCompareRealtime.cpp
        src/PluginProcessorLiveBlind.cpp
        src/PluginProcessorBlindPreference.cpp
        src/live_compare/LiveCompareSharedRing.cpp
        src/live_compare/LiveCompareMatch.cpp
        src/live_compare/LiveCompareOffset.cpp
        src/live_compare/LiveCompareAaxGroup.cpp
        src/local_blind/LocalBlindCaptureService.cpp
        src/local_blind/CapturePairComparison.cpp
        src/local_blind/LocalBlindPreparation.cpp
        src/local_blind/LocalBlindProductSession.cpp
        src/local_blind/LocalBlindTrial.cpp
        src/reference_audition/ReferenceBlindSession.cpp
        src/local_blind/HostContext.cpp
        src/live_compare/ReaperPdcAdapter.cpp
        src/PluginProcessorHostClock.cpp
        src/PluginProcessorMeasurementIngress.cpp
        src/PluginProcessorValidation.cpp
        src/PluginProcessorDisplayState.cpp
        src/PluginProcessorReferenceWatch.cpp
        src/PluginProcessorGuideTransport.cpp src/PluginProcessorReference.cpp src/PluginProcessorReferenceLowerA.cpp src/PluginProcessorPostApp.cpp
        src/PluginProcessorOutputOwnership.cpp
        src/PluginProcessorNote.cpp
        src/PluginEditor.cpp
        ${KIRIN_HYPHA_SHORTCUT_EDITOR_SOURCES} src/PluginEditorFeedback.cpp
        src/PluginEditorLifecycle.cpp
        src/PluginEditorWatchRequest.cpp
        src/PluginEditorHelpLine.cpp
        src/PluginEditorLanguage.cpp
        src/PluginEditorPairPreview.cpp
        src/PluginEditorAppearance.cpp
        src/PluginEditorMenu.cpp
        src/PluginEditorInformation.cpp
        src/PluginEditorMeter.cpp
        src/PluginProcessorAnalysis.cpp
        src/PluginProcessorMeter.cpp
        src/PluginProcessorSignal.cpp
        src/PluginEditorObservatory.cpp
        src/measure/ScreenReaderActive.cpp
        src/HyphaNoteDialog.cpp
        src/PluginEditorAnalysis.cpp
        src/PluginEditorCapture.cpp
        src/CaptureWorkAttachment.cpp
        src/HyphaObservatoryCapture.cpp
        src/HyphaCaptureHistoryAnalysis.cpp
        src/HyphaCaptureHistoryPainter.cpp
        src/HyphaCaptureHistoryTruePeak.cpp
        src/HyphaObservatoryButton.cpp
        src/HyphaObservatoryView.cpp
        src/HyphaObservatoryVu.cpp
        src/HyphaObservatoryViewLayout.cpp
        src/HyphaObservatoryViewState.cpp
        src/HyphaObservatoryViewFooter.cpp
        src/HyphaObservatoryLiveCompare.cpp
        src/HyphaObservatoryFrame.cpp
        src/HyphaObservatoryHistoryInteraction.cpp
        src/HyphaObservatoryMetrics.cpp
        ${KIRIN_HYPHA_OBSERVATORY_MATERIAL_SOURCES}
        src/HyphaObservatoryLevelStrips.cpp
        src/HyphaTimePageNavigation.cpp
        src/HyphaSpacePainter.cpp
        src/HyphaMeasurePainter.cpp
        src/HyphaMonoSumPainter.cpp
        src/HyphaTimeHistoryLayout.cpp
        src/HyphaTimeHistoryPainter.cpp
        src/HyphaRunSummary.cpp
        src/HyphaTypography.cpp
        src/HyphaTextStyle.cpp
        ${KIRIN_HYPHA_LANGUAGE_SOURCES}
        src/HyphaHoverHelpPreference.cpp
        src/appearance/AppearanceContract.cpp
        src/appearance/AppearanceFileLock.cpp
        src/appearance/AppearanceStorage.cpp
        src/appearance/AppearanceService.cpp
        ${KIRIN_HYPHA_WIDGETS_SOURCE} # Shared LED / mycelium background / editable name
        src/HyphaTextButton.cpp
        src/pre_display/PreDisplayController.cpp
        src/pre_display/PreDisplayControllerConnection.cpp
        src/pre_display/PreDisplayPresence.cpp
        src/pre_display/PreDisplayProjection.cpp
        src/pre_display/PreDisplayProtocol.cpp
        src/pre_display/PreDisplayProtocolTime.cpp
        src/pre_display/PreDisplayRepository.cpp
        src/pre_display/PreDisplayTransport.cpp
        ${MAIN_SRC})

    target_compile_definitions(${TARGET} PRIVATE KIRIN_HYPHA_GUIDE_TRANSPORT=1)
    if(APPLE)
        # Keep JUCE's .mm units on CXX; Clang selects ObjC++ from this bridge's suffix.
        target_sources(${TARGET} PRIVATE src/HyphaMeasureOpenMac.mm)
        target_link_libraries(${TARGET} PRIVATE "-framework AppKit")
    else()
        target_sources(${TARGET} PRIVATE src/HyphaMeasureOpenDesktop.cpp)
        if(WIN32)
            target_link_libraries(${TARGET} PRIVATE shell32 shlwapi)
        endif()
    endif()
    hypha_add_update_checking(${TARGET})
    target_link_libraries(${TARGET} PRIVATE juce::juce_cryptography)

    if("${TARGET}" STREQUAL "KirinHyphaPRE")
        target_compile_definitions(${TARGET} PRIVATE KIRIN_HYPHA_PRE_DISPLAY=1)
    else()
        target_sources(${TARGET} PRIVATE
            src/PluginEditorLocalBlind.cpp
            src/PluginEditorLiveBlind.cpp
            ${KIRIN_HYPHA_SHORTCUT_POST_SOURCES}
            src/HyphaBlindScreen.cpp
            src/HyphaLiveBlindComponent.cpp
        src/HyphaLiveBlindPreference.cpp
            src/HyphaVersionBlindScreen.cpp
            src/PluginEditorLiveCompare.cpp
            src/PluginEditorLiveCompareAuto.cpp
            src/HyphaLocalBlindComponent.cpp
            src/HyphaLocalBlindSteps.cpp
        src/HyphaLocalBlindPresentation.cpp
            src/PluginEditorReference.cpp src/PluginEditorReferenceEntry.cpp
            src/PluginEditorReferenceRoles.cpp
            src/PluginEditorReferenceLowerA.cpp
            src/HyphaAbsoluteComponent.cpp
            src/HyphaAbsolutePainter.cpp
            src/HyphaAttackChrome.cpp
            src/HyphaAttackComponent.cpp
            src/HyphaAttackInteraction.cpp
            src/HyphaAttackLanePainter.cpp
            src/HyphaAttackLaneText.cpp
            src/HyphaAttackGlancePainter.cpp
            src/HyphaAttackLoupePainter.cpp
            src/HyphaAttackBandPainter.cpp
            src/HyphaAttackBandPanes.cpp
            src/HyphaAttackBandView.cpp
            src/HyphaAttackBandSummaryPainter.cpp
            src/HyphaAttackBandSummaryWords.cpp
            src/HyphaAttackPainter.cpp
            src/HyphaAttackDepth.cpp
            src/HyphaAttackStage.cpp
            src/HyphaGuideFrequencyOverlay.cpp
            src/HyphaPerceptualComponent.cpp
            src/HyphaPerceptualPainter.cpp
            src/HyphaPsbPainter.cpp
            src/HyphaReferenceComponent.cpp src/HyphaReferenceSelection.cpp
            src/HyphaReferenceComponent.cpp src/HyphaReferenceLayout.cpp src/HyphaReferenceStatusRow.cpp src/HyphaReferenceHelp.cpp src/HyphaReferenceHoverHelp.cpp
            src/HyphaReferenceGuide.cpp
            src/HyphaReferenceControls.cpp
            src/HyphaReferenceRoles.cpp
            src/HyphaReferenceSongList.cpp
            src/HyphaReferenceBalance.cpp
            src/HyphaReferenceStatusModel.cpp
            src/HyphaReferenceStages.cpp
            src/HyphaReferenceRuntimeStatus.cpp
            src/HyphaReferenceCheckTabs.cpp
            src/HyphaReferenceCheckPage.cpp
            src/HyphaReferenceChartMenu.cpp
            src/HyphaReferencePaint.cpp
            src/HyphaReferenceNavigation.cpp
            src/HyphaReferenceAComparison.cpp
            src/HyphaReferenceCueSummary.cpp src/HyphaReferenceCueText.cpp src/HyphaReferenceCompareFacts.cpp
            src/HyphaReferenceCheckNow.cpp
            src/HyphaReferenceVersionPage.cpp
            src/HyphaReferencePreparationWatch.cpp
            src/HyphaReferenceMetricPainter.cpp
            src/HyphaReferenceVisuals.cpp
            src/HyphaReferenceCBandPlot.cpp
            src/HyphaReferenceRangeStrips.cpp

            src/HyphaReferenceComparisonView.cpp

            src/HyphaSpectrumComponent.cpp
            src/HyphaSpectrumInteraction.cpp
            src/HyphaSpectrumPsb.cpp
            src/HyphaSpectrumTooltip.cpp
            src/HyphaSpectrumChromePainter.cpp
            src/HyphaSpectrumProbePainter.cpp
            src/HyphaSpectrumTerrain.cpp
            src/HyphaSpectrumFocusTrail.cpp
            src/HyphaSpectrumFocusTrailPainter.cpp
            src/HyphaSpectrumPainter.cpp
            src/HyphaSpectrumMidSide.cpp
            src/HyphaSpectrumMidSidePainter.cpp
            ${KIRIN_REFERENCE_AUDITION_SOURCES})
        target_link_libraries(${TARGET} PRIVATE juce::juce_audio_formats)
        target_compile_definitions(${TARGET} PRIVATE KIRIN_HYPHA_PRE_DISPLAY=0)
        if(KIRIN_HYPHA_APP_REF_TRIAL)
            target_compile_definitions(${TARGET} PUBLIC KIRIN_HYPHA_APP_REF_TRIAL=1)
            if(APPLE)
                target_sources(${TARGET} PRIVATE src/app_compare/PostHelperMacBundleInspection.cpp
                    src/app_compare/PostHelperMacLaunch.cpp
                    src/app_compare/PostHelperMacActivation.mm)
                set_source_files_properties(src/app_compare/PostHelperMacActivation.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
                target_link_libraries(${TARGET} PRIVATE "-framework CoreFoundation" "-framework Security")
                # Do not advertise native APP from POST if its paired helper
                # cannot mount an independently verified admission provider.
                if(TARGET hypha_mac_post_app_product_service AND TARGET hypha_app_native_admission)
                    target_link_libraries(${TARGET} PRIVATE hypha_mac_post_app_product_service)
                    target_compile_definitions(${TARGET} PRIVATE HYPHA_POST_APP_PRODUCT_SERVICE_TARGET=1)
                endif()
            elseif(WIN32)
                # In-process, user-picked application loopback. No external Windows helper.
                target_sources(${TARGET} PRIVATE src/app_compare/PostAppWinCapture.cpp
                    src/app_compare/PostAppWinIcon.cpp
                    src/app_compare/WinHostWindowWatch.cpp)
                target_link_libraries(${TARGET} PRIVATE mmdevapi ole32 version shell32 avrt
                    advapi32 user32 gdi32)
                target_compile_definitions(${TARGET} PRIVATE HYPHA_POST_APP_PRODUCT_SERVICE_TARGET=1)
            endif()
        endif()
    endif()

    if(TARGET KirinHyphaRustFFI)
        add_dependencies(${TARGET} KirinHyphaRustFFI)
    endif()

    # kirin_hypha_ffi: C ABI header + Rust staticlib (B-052 boundary, unchanged).
    target_include_directories(${TARGET} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/JUCE/modules/juce_audio_processors/format_types/VST3_SDK
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    include(cmake/ProductSignal.cmake)
    # B-054: link the embedded mycelium PNG (provides BinaryData.h to the editor).
    target_link_libraries(${TARGET} PRIVATE ${KIRIN_FFI_LIB} KirinHyphaData ${KIRIN_RUST_NATIVE_LIBS})

    target_compile_definitions(${TARGET} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)          # permitted: built under GPLv3

    # Preserve the component CIDs shipped by the original nih-plug VST3 adapters so existing DAW
    # sessions load the now-common JUCE shell in place. Four big-endian words spell the exact
    # 16-byte IDs; Steinberg INLINE_UID applies the matching Windows byte-order convention.
    if("${TARGET}" STREQUAL "KirinHyphaPRE")
        target_compile_definitions(${TARGET} PRIVATE
            KIRIN_HYPHA_VST3_COMPONENT_UID_1=0x4B697269
            KIRIN_HYPHA_VST3_COMPONENT_UID_2=0x6E487970
            KIRIN_HYPHA_VST3_COMPONENT_UID_3=0x68615052
            KIRIN_HYPHA_VST3_COMPONENT_UID_4=0x45763031)
    elseif("${TARGET}" STREQUAL "KirinHyphaPOST")
        target_compile_definitions(${TARGET} PRIVATE
            KIRIN_HYPHA_VST3_COMPONENT_UID_1=0x4B697269
            KIRIN_HYPHA_VST3_COMPONENT_UID_2=0x6E487970
            KIRIN_HYPHA_VST3_COMPONENT_UID_3=0x6861504F
            KIRIN_HYPHA_VST3_COMPONENT_UID_4=0x53547631)
    endif()

    target_compile_options(${TARGET} PUBLIC
        ${KIRIN_FORCE_INCLUDE_ARGS}
        ${KIRIN_SOURCE_ENCODING_ARGS})

    add_dependencies(${TARGET} HyphaBuildIdentity)
    target_include_directories(${TARGET} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

    if(APPLE OR WIN32)
        # Check the binary flavour in every linked plug-in binary, not merely the source or FFI archive.
        string(REPLACE ";" "," _KIRIN_PLUGIN_ARCHS "${CMAKE_OSX_ARCHITECTURES}")
        foreach(format IN LISTS KIRIN_PLUGIN_FORMATS)
            add_custom_command(TARGET ${TARGET}_${format} POST_BUILD
                COMMAND "${CMAKE_COMMAND}"
                    "-DHYPHA_BINARY=$<TARGET_FILE:${TARGET}_${format}>"
                    "-DHYPHA_U07Q=${KIRIN_HYPHA_U07Q}"
                    "-DHYPHA_MACOS=${APPLE}"
                    "-DHYPHA_ARCHS=${_KIRIN_PLUGIN_ARCHS}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyPluginSlices.cmake"
                VERBATIM)
        endforeach()
    endif()

    if(APPLE AND KIRIN_HYPHA_AAX_ENABLED)
        # These keys are added before PACE/Developer-ID signing. Distribution verification reads
        # them from the signed Info.plist, preventing a version-equal stale AAX from entering a
        # newer release set. Distribution intent is independent of the optional Kimera typeface;
        # the stamp records both facts separately, together with the AudioSuite surface.
        add_custom_command(TARGET ${TARGET}_AAX POST_BUILD
            COMMAND /bin/bash "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/stamp_aax_bundle_identity.sh"
                "$<TARGET_BUNDLE_DIR:${TARGET}_AAX>"
                "${CMAKE_CURRENT_BINARY_DIR}/generated/HyphaBuildIdentity.h"
                "${KIRIN_HYPHA_KIMERA_EMBEDDED}"
                "${KIRIN_HYPHA_AAX_DISTRIBUTION_BUILD}"
            VERBATIM)
    endif()

    # B-130 (G-115-373): juce_audio_utils（AudioThumbnail/CD/DeviceSelector 用・実使用 grep 0）を
    # plugin に必要な最小モジュールへ差し替え。これで juce_audio_utils 由来の DiscRecording.framework
    # link を落とす。AudioProcessor(Editor) は juce_audio_processors、widget は juce_gui_basics。
    # （注: WebKit.framework は juce_gui_extra ← juce_audio_processors の必須依存ゆえ config では落ちない。）
    target_link_libraries(${TARGET}
        PRIVATE
            juce::juce_audio_processors
            juce::juce_gui_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    if(APPLE)
        foreach(format IN LISTS KIRIN_PLUGIN_FORMATS)
            if("${TARGET}" STREQUAL "KirinHyphaPOST")
                kirin_embed_device_reader(${TARGET}_${format})
            endif()
            target_link_options(${TARGET}_${format} PRIVATE
                "LINKER:-unexported_symbol,_kirin_hypha_private_confirm_current_watch"
                "LINKER:-unexported_symbol,_kirin_hypha_private_watch_reference_match_deadline")
        endforeach()
        hypha_au_resource_usage(${TARGET})
    endif()
endfunction()

add_kirin_plugin(KirinHyphaPRE  Khpr "Kirin Hypha PRE"  "PRE Kirin Hypha"  src/PluginMainPRE.cpp  "com.kirinmastering.hypha.pre")
add_kirin_plugin(KirinHyphaPOST Khpo "Kirin Hypha POST" "POST Kirin Hypha" src/PluginMainPOST.cpp "com.kirinmastering.hypha.post")

include(cmake/U07Q.cmake)
if(KIRIN_HYPHA_STOPPED_EVIDENCE)
    if(KIRIN_HYPHA_U07Q OR KIRIN_HYPHA_AAX_DISTRIBUTION_BUILD)
        message(FATAL_ERROR "Stopped-pair evidence is a separate private diagnostic build")
    endif()
    foreach(plugin IN ITEMS KirinHyphaPRE KirinHyphaPOST)
        target_compile_definitions(${plugin} PRIVATE KIRIN_HYPHA_STOPPED_EVIDENCE=1)
    endforeach()
endif()
include(cmake/PdcValidation.cmake)

option(KIRIN_HYPHA_BUILD_AUDIO_TRANSPARENCY_TESTS
    "Build the in-place AU/VST3 bit-transparency host contract" OFF)
if(KIRIN_HYPHA_BUILD_AUDIO_TRANSPARENCY_TESTS)
    juce_add_console_app(KirinAudioTransparencyContractTests
        PRODUCT_NAME "Kirin Audio Transparency Contract Tests")
    target_sources(KirinAudioTransparencyContractTests PRIVATE
        tests/audio_transparency_contract_test.cpp)
    target_compile_definitions(KirinAudioTransparencyContractTests PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_VST=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    if(APPLE)
        target_compile_definitions(KirinAudioTransparencyContractTests PRIVATE
            JUCE_PLUGINHOST_AU=1)
        target_sources(KirinAudioTransparencyContractTests PRIVATE
            tests/LoadedBundleProof.cpp)
        target_link_libraries(KirinAudioTransparencyContractTests PRIVATE
            "-framework CoreFoundation"
            "-framework CoreAudioKit"
            "-framework AudioUnit")
    endif()
    target_compile_options(KirinAudioTransparencyContractTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_link_libraries(KirinAudioTransparencyContractTests PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    # The host opens in-place product bundles under an isolated test HOME.
    # JUCE supplies the artifact root, including the packaged Windows directory.
    if((APPLE OR WIN32) AND TARGET KirinHyphaPRE_VST3 AND TARGET KirinHyphaPOST_VST3)
        enable_testing()
        add_dependencies(KirinAudioTransparencyContractTests KirinHyphaPRE_VST3 KirinHyphaPOST_VST3)
        get_target_property(_transparency_pre KirinHyphaPRE_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
        get_target_property(_transparency_post KirinHyphaPOST_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
        set(_transparency_args "${_transparency_pre}" "${_transparency_post}")
        if(APPLE AND TARGET KirinHyphaPRE_AU AND TARGET KirinHyphaPOST_AU)
            add_dependencies(KirinAudioTransparencyContractTests KirinHyphaPRE_AU KirinHyphaPOST_AU)
            get_target_property(_transparency_pre_au KirinHyphaPRE_AU JUCE_PLUGIN_ARTEFACT_FILE)
            get_target_property(_transparency_post_au KirinHyphaPOST_AU JUCE_PLUGIN_ARTEFACT_FILE)
            list(APPEND _transparency_args "${_transparency_pre_au}" "${_transparency_post_au}")
        endif()
        add_test(NAME kirin_audio_transparency_bundle COMMAND KirinAudioTransparencyContractTests ${_transparency_args})
    endif()
endif()

option(KIRIN_HYPHA_BUILD_SURROUND_ADMISSION_TEST
    "Build the isolated surround admission contract, without loading a host" OFF)
if(KIRIN_HYPHA_BUILD_SURROUND_ADMISSION_TEST)
    enable_testing()
    juce_add_console_app(KirinSurroundProductAdmissionContractTests
        PRODUCT_NAME "Kirin Surround Product Admission Contract Tests")
    target_sources(KirinSurroundProductAdmissionContractTests PRIVATE
        tests/SurroundProductAdmissionContractTest.cpp)
    target_include_directories(KirinSurroundProductAdmissionContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_definitions(KirinSurroundProductAdmissionContractTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_compile_options(KirinSurroundProductAdmissionContractTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_link_libraries(KirinSurroundProductAdmissionContractTests PRIVATE
        juce::juce_audio_processors
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_surround_product_admission_contract
        COMMAND KirinSurroundProductAdmissionContractTests)
endif()

option(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS
    "Build the native-font and fixed-geometry UI render contract test" OFF)
include(cmake/LocalBlind.cmake)
include(cmake/LiveCompare.cmake)
include(cmake/AaxAnalysis.cmake)
option(KIRIN_HYPHA_BUILD_REFERENCE_PREVIEW_RENDERER
    "Build the display-only Reference preview renderer used by Kirin OS" ON)
if(KIRIN_HYPHA_BUILD_REFERENCE_PREVIEW_RENDERER)
    enable_testing()
    juce_add_console_app(KirinHyphaReferencePreviewRenderer
        PRODUCT_NAME "Kirin Hypha Reference Preview Renderer")
    target_sources(KirinHyphaReferencePreviewRenderer PRIVATE
        ${KIRIN_HYPHA_TIME_SNAPSHOT_SOURCES}
        tools/ReferencePreviewRenderer.cpp
        src/HyphaBlindScreen.cpp
        src/HyphaVersionBlindScreen.cpp
        src/HyphaTextButton.cpp
        src/HyphaCaptureHistoryAnalysis.cpp
        src/HyphaCaptureHistoryPainter.cpp
        src/HyphaCaptureHistoryTruePeak.cpp
        src/HyphaReferenceComponent.cpp src/HyphaReferenceSelection.cpp
        src/HyphaReferenceComponent.cpp src/HyphaReferenceLayout.cpp src/HyphaReferenceStatusRow.cpp src/HyphaReferenceHelp.cpp src/HyphaReferenceHoverHelp.cpp
        src/HyphaReferenceGuide.cpp
        src/HyphaReferenceControls.cpp
        src/HyphaReferenceRoles.cpp
        src/HyphaReferenceSongList.cpp
        src/HyphaReferenceBalance.cpp
        src/HyphaReferenceStatusModel.cpp
        src/HyphaReferenceStages.cpp
        src/HyphaReferenceRuntimeStatus.cpp
        src/HyphaReferenceCheckTabs.cpp
        src/HyphaReferenceCheckPage.cpp
        src/HyphaReferenceChartMenu.cpp
        src/HyphaReferencePaint.cpp
        src/HyphaReferenceNavigation.cpp
        src/HyphaReferenceAComparison.cpp
        src/HyphaReferenceCueSummary.cpp src/HyphaReferenceCueText.cpp src/HyphaReferenceCompareFacts.cpp
        src/HyphaReferenceCheckNow.cpp
        src/HyphaReferenceVersionPage.cpp
        src/HyphaReferencePreparationWatch.cpp
        src/HyphaReferenceMetricPainter.cpp
        src/HyphaReferenceVisuals.cpp
        src/HyphaReferenceCBandPlot.cpp
        src/HyphaReferenceRangeStrips.cpp
        src/reference_audition/ReferenceDynamicsRange.cpp

        src/HyphaReferenceComparisonView.cpp


        src/HyphaObservatoryButton.cpp
        src/HyphaObservatoryFrame.cpp
        src/HyphaObservatoryHistoryInteraction.cpp
        src/HyphaObservatoryLevelStrips.cpp
        src/HyphaObservatoryMetrics.cpp
        ${KIRIN_HYPHA_OBSERVATORY_MATERIAL_SOURCES}
        src/HyphaObservatoryView.cpp
        src/HyphaObservatoryVu.cpp
        src/HyphaObservatoryViewLayout.cpp
        src/HyphaObservatoryViewFooter.cpp
        src/HyphaObservatoryLiveCompare.cpp
        src/HyphaObservatoryViewState.cpp
        src/HyphaSpacePainter.cpp
        src/HyphaMeasurePainter.cpp
        src/HyphaMonoSumPainter.cpp
        src/HyphaTimeHistoryLayout.cpp
        src/HyphaTimeHistoryPainter.cpp
        src/HyphaRunSummary.cpp
        src/HyphaTypography.cpp
        src/HyphaTextStyle.cpp
        ${KIRIN_HYPHA_LANGUAGE_SOURCES}
        ${KIRIN_HYPHA_WIDGETS_SOURCE})
    target_compile_definitions(KirinHyphaReferencePreviewRenderer PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_compile_options(KirinHyphaReferencePreviewRenderer PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinHyphaReferencePreviewRenderer PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinHyphaReferencePreviewRenderer PRIVATE
        KirinHyphaData
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    # ABCV の 4 つの要求の例（C の画面・MATCH のある C・VERSION BLIND の表示例・日本語）で PNG を出す。
    add_test(NAME kirin_hypha_reference_preview_renderer
        COMMAND ${CMAKE_COMMAND}
            -DRENDERER=$<TARGET_FILE:KirinHyphaReferencePreviewRenderer>
            -DFIXTURES=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures
            -DOUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ReferencePreviewFixtures.cmake)
    set_tests_properties(kirin_hypha_reference_preview_renderer PROPERTIES
        PASS_REGULAR_EXPRESSION "renderer_version")
endif()
if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    enable_testing()
    add_executable(KirinVuNeedleMotionTests tests/VuNeedleMotionTest.cpp)
    target_compile_features(KirinVuNeedleMotionTests PRIVATE cxx_std_17)
    target_include_directories(KirinVuNeedleMotionTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    add_test(NAME kirin_vu_needle_motion COMMAND KirinVuNeedleMotionTests)
    add_executable(KirinMeasureSurfaceContractTests tests/measure_surface_contract_test.cpp)
    target_compile_features(KirinMeasureSurfaceContractTests PRIVATE cxx_std_17)
    target_include_directories(KirinMeasureSurfaceContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinMeasureSurfaceContractTests PRIVATE juce::juce_gui_basics)
    add_test(NAME kirin_measure_surface_contract COMMAND KirinMeasureSurfaceContractTests)
    add_executable(KirinMeasureFileWorkerContractTests
        tests/measure_file_worker_contract_test.cpp src/HyphaMeasureLocalFileMove.cpp)
    target_compile_features(KirinMeasureFileWorkerContractTests PRIVATE cxx_std_17)
    target_compile_options(KirinMeasureFileWorkerContractTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinMeasureFileWorkerContractTests PRIVATE
        KIRIN_MEASURE_FILE_WORKER_TEST=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_include_directories(KirinMeasureFileWorkerContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinMeasureFileWorkerContractTests PRIVATE juce::juce_cryptography)
    # CTest selects the native working path (including spaces/non-ASCII); the
    # test creates a new empty child per invocation, not a reused output root.
    set(kirin_measure_file_worker_dir "${CMAKE_CURRENT_BINARY_DIR}/measure-file-worker-test")
    file(MAKE_DIRECTORY "${kirin_measure_file_worker_dir}")
    add_test(NAME kirin_measure_file_worker_contract COMMAND KirinMeasureFileWorkerContractTests)
    set_tests_properties(kirin_measure_file_worker_contract PROPERTIES
        WORKING_DIRECTORY "${kirin_measure_file_worker_dir}" TIMEOUT 30)
    add_executable(KirinMeasureRecoveryWorkerContractTests
        tests/N1644BackupNativeWorkerContract.cpp src/HyphaMeasureLocalFileMove.cpp)
    target_compile_features(KirinMeasureRecoveryWorkerContractTests PRIVATE cxx_std_17)
    target_compile_options(KirinMeasureRecoveryWorkerContractTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinMeasureRecoveryWorkerContractTests PRIVATE
        KIRIN_MEASURE_RECOVERY_NATIVE_FIXTURE=1 KIRIN_MEASURE_FILE_WORKER_TEST=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_include_directories(KirinMeasureRecoveryWorkerContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinMeasureRecoveryWorkerContractTests PRIVATE juce::juce_cryptography)
    set(kirin_measure_recovery_worker_dir "${CMAKE_CURRENT_BINARY_DIR}/measure-recovery-worker-scratch")
    file(MAKE_DIRECTORY "${kirin_measure_recovery_worker_dir}")
    add_test(NAME kirin_measure_recovery_worker_contract
        COMMAND ${CMAKE_COMMAND}
            "-DRECOVERY_TEST_EXECUTABLE=$<TARGET_FILE:KirinMeasureRecoveryWorkerContractTests>"
            "-DRECOVERY_TEST_SCRATCH_PARENT=${kirin_measure_recovery_worker_dir}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunMeasureRecoveryWorkerFixture.cmake")
    set_tests_properties(kirin_measure_recovery_worker_contract PROPERTIES TIMEOUT 70)
    add_test(NAME kirin_measure_recovery_worker_independence
        COMMAND ${CMAKE_COMMAND}
            "-DRECOVERY_TEST_EXECUTABLE=$<TARGET_FILE:KirinMeasureRecoveryWorkerContractTests>"
            "-DRECOVERY_TEST_SCRATCH_PARENT=${kirin_measure_recovery_worker_dir}"
            "-DRECOVERY_TEST_CASE=independence"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunMeasureRecoveryWorkerFixture.cmake")
    set_tests_properties(kirin_measure_recovery_worker_independence PROPERTIES TIMEOUT 70)
    juce_add_console_app(KirinUiRenderContractTests
        PRODUCT_NAME "Kirin UI Render Contract Tests")
    target_sources(KirinUiRenderContractTests PRIVATE
        src/HyphaNoteDialog.cpp
        ${KIRIN_HYPHA_TIME_SNAPSHOT_SOURCES}
        ${KIRIN_HYPHA_ATTACK_V2_SOURCES}
        tests/TimeSnapshotContractTest.cpp
        tests/SessionCoverageContractTest.cpp
        tests/ui_render_contract_test.cpp src/HyphaMeasureLocalFileMove.cpp
        src/HostExecutableIdentity.cpp
        tests/SpectrumRenderTest.cpp
        tests/AbsoluteTimelineContractTest.cpp
        tests/AbsoluteSpectrumContractTest.cpp
        tests/PerceptualHistoryContractTest.cpp
        tests/SpectrumInteractionContractTest.cpp
        tests/SpectrumShapeContractTest.cpp
        tests/SpectrumFocusTrailContractTest.cpp
        tests/SpectrumPresentationContractTest.cpp
        tests/GuideFrequencyOverlayContractTest.cpp
        tests/HybridVuContractTest.cpp
        tests/IvoryVuContractTest.cpp
        tests/LuNeedleContractTest.cpp
        tests/LuNeedleFaceContractTest.cpp
        tests/MetricFaceContractTest.cpp
        tests/ComparisonPresentationContractTest.cpp
        tests/ObservatoryViewContractTest.cpp
        tests/LiveCompareFooterContractTest.cpp
        tests/SurroundObservatoryContractTest.cpp
        tests/JungleAppearanceContractTest.cpp
        tests/ObservatoryCaptureContractTest.cpp
        tests/ObservatoryCompositeContractTest.cpp
        tests/ObservationPageContractTest.cpp
        tests/CaptureHistoryContractTest.cpp
        tests/SpaceFieldContractTest.cpp
        tests/TimeFieldContractTest.cpp
        tests/TimeHistoryContractTest.cpp
        tests/TimePageNavigationContractTest.cpp
        tests/TypographyContractTest.cpp
        tests/RunSummaryContractTest.cpp
        tests/ReferenceAuditionComponentContractTest.cpp
        src/HyphaBlindScreen.cpp
        src/HyphaLiveBlindComponent.cpp
        src/HyphaLiveBlindPreference.cpp
        src/HyphaVersionBlindScreen.cpp
        src/HyphaLocalBlindComponent.cpp
        src/HyphaLocalBlindSteps.cpp
        src/HyphaLocalBlindPresentation.cpp
        tests/OsAccessUiContractTest.cpp
        src/HyphaObservatoryCapture.cpp
        src/HyphaCaptureHistoryAnalysis.cpp
        src/HyphaCaptureHistoryPainter.cpp
        src/HyphaCaptureHistoryTruePeak.cpp
        src/HyphaObservatoryButton.cpp
        src/HyphaObservatoryView.cpp
        src/HyphaObservatoryVu.cpp
        src/HyphaObservatoryViewLayout.cpp
        src/HyphaObservatoryViewState.cpp
        src/HyphaObservatoryViewFooter.cpp
        src/HyphaObservatoryLiveCompare.cpp
        src/HyphaObservatoryFrame.cpp
        src/HyphaObservatoryHistoryInteraction.cpp
        src/HyphaObservatoryMetrics.cpp
        ${KIRIN_HYPHA_OBSERVATORY_MATERIAL_SOURCES}
        src/HyphaObservatoryLevelStrips.cpp
        src/HyphaTimePageNavigation.cpp
        src/HyphaSpacePainter.cpp
        src/HyphaMeasurePainter.cpp
        src/HyphaMonoSumPainter.cpp
        src/HyphaTimeHistoryLayout.cpp
        src/HyphaTimeHistoryPainter.cpp
        src/HyphaRunSummary.cpp
        src/HyphaTypography.cpp
        src/HyphaTextStyle.cpp
        ${KIRIN_HYPHA_LANGUAGE_SOURCES}
        src/HyphaHoverHelpPreference.cpp
        src/HyphaGuideFrequencyOverlay.cpp
        src/HyphaAbsoluteComponent.cpp
        src/HyphaAbsolutePainter.cpp
        src/HyphaAttackChrome.cpp
        src/HyphaAttackComponent.cpp
        src/HyphaAttackInteraction.cpp
        src/HyphaAttackLanePainter.cpp
        src/HyphaAttackLaneText.cpp
        src/HyphaAttackGlancePainter.cpp
        src/HyphaAttackLoupePainter.cpp
        src/HyphaAttackBandPainter.cpp
        src/HyphaAttackBandPanes.cpp
        src/HyphaAttackBandView.cpp
        src/HyphaAttackBandSummaryPainter.cpp
        src/HyphaAttackBandSummaryWords.cpp
        src/HyphaAttackPainter.cpp
        src/HyphaAttackDepth.cpp
        src/HyphaAttackStage.cpp
        src/HyphaPerceptualComponent.cpp
        src/HyphaPerceptualPainter.cpp
        src/HyphaReferenceComponent.cpp src/HyphaReferenceSelection.cpp
        src/HyphaReferenceComponent.cpp src/HyphaReferenceLayout.cpp src/HyphaReferenceStatusRow.cpp src/HyphaReferenceHelp.cpp src/HyphaReferenceHoverHelp.cpp
        src/HyphaReferenceGuide.cpp
        src/HyphaReferenceControls.cpp
        src/HyphaReferenceRoles.cpp
        src/HyphaReferenceSongList.cpp
        src/HyphaReferenceBalance.cpp
        src/HyphaReferenceStatusModel.cpp
        src/HyphaReferenceStages.cpp
        src/HyphaReferenceRuntimeStatus.cpp
        src/HyphaReferenceCheckTabs.cpp
        src/HyphaReferenceCheckPage.cpp
        src/HyphaReferenceChartMenu.cpp
        src/HyphaReferencePaint.cpp
        src/HyphaReferenceNavigation.cpp
        src/HyphaReferenceAComparison.cpp
        src/HyphaReferenceCueSummary.cpp src/HyphaReferenceCueText.cpp src/HyphaReferenceCompareFacts.cpp
        src/HyphaReferenceCheckNow.cpp
        src/HyphaReferenceVersionPage.cpp
        src/HyphaReferencePreparationWatch.cpp
        src/HyphaReferenceMetricPainter.cpp
        src/HyphaReferenceVisuals.cpp
        src/HyphaReferenceCBandPlot.cpp
        src/HyphaReferenceRangeStrips.cpp
        src/reference_audition/ReferenceDynamicsRange.cpp
        src/reference_audition/ReferenceLiveWindowLoudness.cpp

        src/HyphaReferenceComparisonView.cpp


        src/HyphaTextButton.cpp
        src/HyphaPsbPainter.cpp
        src/HyphaSpectrumComponent.cpp
        src/HyphaSpectrumInteraction.cpp
        src/HyphaSpectrumPsb.cpp
        src/HyphaSpectrumTooltip.cpp
        src/HyphaSpectrumChromePainter.cpp
        src/HyphaSpectrumProbePainter.cpp
        src/HyphaSpectrumTerrain.cpp
        src/HyphaSpectrumFocusTrail.cpp
        src/HyphaSpectrumFocusTrailPainter.cpp
        src/HyphaSpectrumPainter.cpp
        src/HyphaSpectrumMidSide.cpp
        src/HyphaSpectrumMidSidePainter.cpp
        ${KIRIN_HYPHA_WIDGETS_SOURCE})
    target_compile_definitions(KirinUiRenderContractTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_compile_options(KirinUiRenderContractTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/bigobj>)
    target_include_directories(KirinUiRenderContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinUiRenderContractTests PRIVATE
        KirinHyphaData
        juce::juce_cryptography
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    if(MSVC)
        # This all-screen contract deliberately keeps several ~200 KiB UI fixtures alive at once.
        # DAW editors are heap-owned, but the test fixtures are automatic objects; reserve enough
        # stack for the complete suite instead of silently skipping Windows render coverage.
        target_link_options(KirinUiRenderContractTests PRIVATE "/STACK:8388608")
    endif()
    include(cmake/ReferenceVisualMeasurementTest.cmake)
    kirin_reference_visual_measurement_test(KirinUiRenderContractTests)
    foreach(case IN ITEMS save helper audio version matrix)
        add_test(NAME kirin_fault_${case} COMMAND KirinUiRenderContractTests --fault-${case})
    endforeach()
    add_test(NAME kirin_hybrid_vu_contract COMMAND KirinUiRenderContractTests --hybrid-vu-only)
    add_test(NAME kirin_candidate_v2_notice_render COMMAND KirinUiRenderContractTests --candidate-v2-notices-only)
    add_test(NAME kirin_all_surface_text_v3 COMMAND KirinUiRenderContractTests --other-surface-text-v3-only)
    add_test(NAME kirin_lu_needle_contract COMMAND KirinUiRenderContractTests --lu-needle-only)
    add_test(NAME kirin_vu_animator_lifecycle COMMAND KirinUiRenderContractTests --vu-animation-only)
    add_test(NAME kirin_vu_frame_performance COMMAND KirinUiRenderContractTests --vu-performance-only)
    add_test(NAME kirin_vu_layer_parity COMMAND KirinUiRenderContractTests --vu-layer-only)
    add_test(NAME kirin_vu_frame_trace COMMAND KirinUiRenderContractTests --vu-frame-trace-only)
    add_test(NAME kirin_ui_render_contract COMMAND KirinUiRenderContractTests)
    add_test(NAME kirin_stopped_words COMMAND KirinUiRenderContractTests --stop-words-only)
    foreach(bpm IN ITEMS 0 120 123)
        add_test(NAME kirin_warming_laps_${bpm} COMMAND KirinUiRenderContractTests --warming-laps-${bpm})
    endforeach()
    add_test(NAME kirin_replay_after_stop COMMAND KirinUiRenderContractTests --stopped-history-only)
    add_test(NAME kirin_stopped_tail COMMAND KirinUiRenderContractTests --stopped-tail-only)
    add_test(NAME kirin_sound_headline COMMAND KirinUiRenderContractTests --sound-headline-only)
    add_test(NAME kirin_freq_delta_weak_bands COMMAND KirinUiRenderContractTests --delta-weak-bands-only)
    add_test(NAME kirin_measure_app_text_matrix COMMAND KirinUiRenderContractTests --measure-app-text-only)
    add_test(NAME kirin_measure_current_terrain_hint COMMAND KirinUiRenderContractTests --measure-current-terrain-only)
    add_test(NAME kirin_p07_notice_language_contract COMMAND KirinUiRenderContractTests --language-only)
    add_test(NAME kirin_p07_notice_footer_contract COMMAND KirinUiRenderContractTests --footer-short-notice-only)
    add_test(NAME kirin_ui_feedback_link_contract COMMAND KirinUiRenderContractTests --feedback-link-only)
    add_test(NAME kirin_spectrum_path_reuse COMMAND KirinUiRenderContractTests --freq-path-reuse-only)
    add_test(NAME kirin_spectrum_aperture_row COMMAND KirinUiRenderContractTests --freq-aperture-row-only)
    add_test(NAME kirin_reference_preparation_status COMMAND KirinUiRenderContractTests --reference-preparation-only)
    add_test(NAME kirin_auto_readonly_delta_chart COMMAND KirinUiRenderContractTests --auto-readonly-delta-chart-only)
    add_test(NAME kirin_auto_readonly_top_five COMMAND KirinUiRenderContractTests --auto-readonly-top-five-only)
    add_test(NAME kirin_stereo_tail_marks COMMAND KirinUiRenderContractTests --stereo-tail-marks-only)
    set_tests_properties(kirin_stereo_tail_marks PROPERTIES TIMEOUT 60)
    include(cmake/SnapshotContracts.cmake)
    add_test(NAME kirin_product_entry_contract
        COMMAND KirinUiRenderContractTests --product-entry-only)
    add_test(NAME kirin_ui_typography_contract
        COMMAND KirinUiRenderContractTests --typography-only)
    add_test(NAME kirin_time_history_contract
        COMMAND KirinUiRenderContractTests --time-history-only)
    add_test(NAME kirin_analysis_demand_contract
        COMMAND KirinUiRenderContractTests --analysis-demand-only)

    juce_add_console_app(KirinAppearanceContractTests
        PRODUCT_NAME "Kirin Appearance Contract Tests")
    target_sources(KirinAppearanceContractTests PRIVATE
        tests/appearance_contract_test.cpp
        src/appearance/AppearanceTestWriteGuard.cpp
        src/appearance/AppearanceContract.cpp
        src/appearance/AppearanceFileLock.cpp
        src/appearance/AppearanceStorage.cpp
        src/appearance/AppearanceService.cpp
        src/HyphaUiWriteQueue.cpp)
    target_compile_definitions(KirinAppearanceContractTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    if(WIN32)
        target_link_libraries(KirinAppearanceContractTests PRIVATE shell32 ole32)
    endif()
    target_compile_options(KirinAppearanceContractTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_link_libraries(KirinAppearanceContractTests PRIVATE
        juce::juce_core
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_appearance_contract COMMAND KirinAppearanceContractTests)

    juce_add_console_app(KirinGuideFrequencyOverlayContractTests
        PRODUCT_NAME "Kirin Guide Frequency Overlay Contract Tests")
    target_sources(KirinGuideFrequencyOverlayContractTests PRIVATE
        tests/GuideFrequencyOverlayContractTest.cpp
        src/HyphaGuideFrequencyOverlay.cpp
        src/HyphaPsbPainter.cpp
        src/HyphaSpectrumComponent.cpp
        src/HyphaSpectrumInteraction.cpp
        src/HyphaSpectrumPsb.cpp
        src/HyphaSpectrumTooltip.cpp
        src/HyphaSpectrumChromePainter.cpp
        src/HyphaSpectrumProbePainter.cpp
        src/HyphaSpectrumTerrain.cpp
        src/HyphaSpectrumFocusTrail.cpp
        src/HyphaSpectrumFocusTrailPainter.cpp
        src/HyphaSpectrumPainter.cpp
        src/HyphaSpectrumMidSide.cpp
        src/HyphaSpectrumMidSidePainter.cpp
        src/HyphaTypography.cpp
        src/HyphaTextStyle.cpp
        ${KIRIN_HYPHA_LANGUAGE_SOURCES})
    target_compile_definitions(KirinGuideFrequencyOverlayContractTests PRIVATE
        KIRIN_GUIDE_OVERLAY_STANDALONE=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_compile_options(KirinGuideFrequencyOverlayContractTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinGuideFrequencyOverlayContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    # HyphaSpectrumTooltip asks the Rust band-trust rule (FREQTRUST, HN 207).
    if(TARGET KirinHyphaRustFFI)
        add_dependencies(KirinGuideFrequencyOverlayContractTests KirinHyphaRustFFI)
    endif()
    target_link_libraries(KirinGuideFrequencyOverlayContractTests PRIVATE
        KirinHyphaData
        ${KIRIN_FFI_LIB} ${KIRIN_RUST_NATIVE_LIBS}
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_guide_frequency_overlay_contract
        COMMAND KirinGuideFrequencyOverlayContractTests)

    juce_add_console_app(KirinAttackUiContractTests
        PRODUCT_NAME "Kirin ATTACK UI Contract Tests")
    target_sources(KirinAttackUiContractTests PRIVATE
        ${KIRIN_HYPHA_ATTACK_V2_SOURCES}
        tests/AttackV2PresentationContractTest.cpp
        tests/AttackUiContractTest.cpp
        src/HyphaAttackChrome.cpp
        src/HyphaAttackComponent.cpp
        src/HyphaAttackInteraction.cpp
        src/HyphaAttackLanePainter.cpp
        src/HyphaAttackLaneText.cpp
        src/HyphaAttackGlancePainter.cpp
        src/HyphaAttackLoupePainter.cpp
        src/HyphaAttackBandPainter.cpp
        src/HyphaAttackBandPanes.cpp
        src/HyphaAttackBandView.cpp
        src/HyphaAttackBandSummaryPainter.cpp
        src/HyphaAttackBandSummaryWords.cpp
        src/HyphaAttackPainter.cpp
        src/HyphaAttackDepth.cpp
        src/HyphaAttackStage.cpp
        src/HyphaTypography.cpp
        src/HyphaTextStyle.cpp
        ${KIRIN_HYPHA_LANGUAGE_SOURCES})
    target_compile_definitions(KirinAttackUiContractTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_compile_options(KirinAttackUiContractTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinAttackUiContractTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinAttackUiContractTests PRIVATE
        KirinHyphaData
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_attack_ui_contract COMMAND KirinAttackUiContractTests)
endif()

option(KIRIN_HYPHA_BUILD_PRE_DISPLAY_TESTS
    "Build the executable PRE display protocol and repository tests" OFF)
if(KIRIN_HYPHA_BUILD_PRE_DISPLAY_TESTS)
    enable_testing()
    juce_add_console_app(KirinPreDisplayRuntimeTests
        PRODUCT_NAME "Kirin PRE Display Runtime Tests")
    target_sources(KirinPreDisplayRuntimeTests PRIVATE
        tests/pre_display_runtime_test.cpp
        src/pre_display/PreDisplayController.cpp
        src/pre_display/PreDisplayControllerConnection.cpp
        src/pre_display/PreDisplayPresence.cpp
        src/pre_display/PreDisplayProjection.cpp
        src/pre_display/PreDisplayProtocol.cpp
        src/pre_display/PreDisplayProtocolTime.cpp
        src/pre_display/PreDisplayRepository.cpp
        src/pre_display/PreDisplayTransport.cpp)
    target_compile_definitions(KirinPreDisplayRuntimeTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(KirinPreDisplayRuntimeTests PRIVATE
        juce::juce_core
        juce::juce_cryptography
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_pre_display_runtime COMMAND KirinPreDisplayRuntimeTests)
    set_tests_properties(kirin_pre_display_runtime PROPERTIES
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

    juce_add_console_app(KirinCaptureWorkAttachmentTests
        PRODUCT_NAME "Kirin CAPTURE Work Attachment Tests")
    target_sources(KirinCaptureWorkAttachmentTests PRIVATE
        tests/CaptureWorkAttachmentTest.cpp
        src/CaptureWorkAttachment.cpp
        src/pre_display/PreDisplayProtocol.cpp
        src/pre_display/PreDisplayProtocolTime.cpp)
    target_compile_definitions(KirinCaptureWorkAttachmentTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(KirinCaptureWorkAttachmentTests PRIVATE
        juce::juce_core
        juce::juce_cryptography
        juce::juce_graphics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_capture_work_attachment COMMAND KirinCaptureWorkAttachmentTests)
endif()

option(KIRIN_HYPHA_BUILD_REFERENCE_AUDITION_TESTS
    "Build the Kirin OS to Hypha Reference audition contract tests" OFF)
if(KIRIN_HYPHA_BUILD_REFERENCE_AUDITION_TESTS)
    enable_testing()
    if(APPLE AND KIRIN_HYPHA_APP_REF_TRIAL)
        add_executable(KirinMacAppPickerAccessibilityTests tests/MacAppPickerAccessibilityTest.mm)
        target_compile_features(KirinMacAppPickerAccessibilityTests PRIVATE cxx_std_17)
        target_compile_options(KirinMacAppPickerAccessibilityTests PRIVATE -fobjc-arc)
        target_link_libraries(KirinMacAppPickerAccessibilityTests PRIVATE
            "-framework AppKit" "-framework QuartzCore" "-framework CoreAudio")
        add_test(NAME kirin_mac_app_picker_accessibility COMMAND KirinMacAppPickerAccessibilityTests)
    endif()
    add_executable(KirinReferenceContentCorrelationTests
        tests/reference_content_correlation_test.cpp
        src/reference_audition/ReferenceContentCorrelation.cpp)
    target_compile_features(KirinReferenceContentCorrelationTests PRIVATE cxx_std_17)
    add_test(NAME kirin_reference_content_correlation COMMAND KirinReferenceContentCorrelationTests)
    # The one table that decides which comparison may take POST (OutputOwnership.h).
    add_executable(KirinOutputOwnershipTests tests/output_ownership_test.cpp)
    target_compile_features(KirinOutputOwnershipTests PRIVATE cxx_std_17)
    add_test(NAME kirin_output_ownership COMMAND KirinOutputOwnershipTests)
    add_executable(KirinAppCompareMeasurementTests tests/app_compare_measurement_test.cpp
        src/reference_audition/ReferenceLiveWindowLoudness.cpp)
    target_include_directories(KirinAppCompareMeasurementTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    if(TARGET KirinHyphaRustFFI)
        add_dependencies(KirinAppCompareMeasurementTests KirinHyphaRustFFI)
    endif()
    target_link_libraries(KirinAppCompareMeasurementTests PRIVATE ${KIRIN_FFI_LIB} ${KIRIN_RUST_NATIVE_LIBS})
    if(APPLE)
        # This standalone target has no JUCE module to supply the framework
        # used by the Rust static library's macOS time-zone support.
        target_link_libraries(KirinAppCompareMeasurementTests PRIVATE "-framework CoreFoundation")
    endif()
    target_compile_features(KirinAppCompareMeasurementTests PRIVATE cxx_std_17)
    foreach(case RANGE 1 8)
        add_test(NAME kirin_app_compare_match_${case} COMMAND KirinAppCompareMeasurementTests match ${case})
    endforeach()
    foreach(case RANGE 1 8)
        add_test(NAME kirin_app_compare_latency_${case} COMMAND KirinAppCompareMeasurementTests latency ${case})
    endforeach()
    add_test(NAME kirin_app_native_rate_buffer_matrix COMMAND KirinAppCompareMeasurementTests rate-buffer 1)
    juce_add_console_app(KirinReferenceAuditionRuntimeTests
        PRODUCT_NAME "Kirin Reference Audition Runtime Tests")
    target_sources(KirinReferenceAuditionRuntimeTests PRIVATE
        tests/reference_audition_runtime_test.cpp
        tests/reference_runtime_v2_source_cache_test.cpp
        tests/reference_runtime_v2_workspace_test.cpp
        tests/reference_library_test.cpp
        tests/reference_library_cold_media_test.cpp
        tests/reference_library_sets_test.cpp
        tests/reference_library_skipped_test.cpp
        tests/reference_auto_version_test.cpp
        tests/reference_live_window_test.cpp
        tests/reference_tracking_gain_test.cpp
        tests/reference_abcv_roles_test.cpp
        tests/reference_cue_restart_test.cpp tests/ReferenceCommitWait.cpp
        tests/reference_lower_a_test.cpp
        tests/reference_abcv_test.cpp
        tests/reference_kirin_spectrum_test.cpp
        tests/reference_blauert_bands_test.cpp
        tests/reference_dynamics_range_test.cpp
        tests/reference_kirin_fingerprint_test.cpp
        tests/reference_pending_audition_test.cpp
        tests/ReferenceStartIntentTableTest.cpp
        tests/reference_calibration_regression_test.cpp
        tests/reference_content_alignment_test.cpp tests/reference_mono_version_test.cpp
        tests/reference_real_content_alignment_test.cpp
        tests/reference_rt_probe.cpp
        tests/reference_visual_test.cpp
        tests/reference_a_input_test.cpp
        src/reference_audition/ReferenceBlindSession.cpp
        ${KIRIN_REFERENCE_AUDITION_SOURCES})
    target_compile_definitions(KirinReferenceAuditionRuntimeTests PRIVATE
        JUCE_WEB_BROWSER=0 KIRIN_REFERENCE_TEST_COMMIT_OBSERVER=1
        JUCE_USE_CURL=0
        KIRIN_REFERENCE_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    target_compile_options(KirinReferenceAuditionRuntimeTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinReferenceAuditionRuntimeTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    if(TARGET KirinHyphaRustFFI)
        add_dependencies(KirinReferenceAuditionRuntimeTests KirinHyphaRustFFI)
    endif()
    target_link_libraries(KirinReferenceAuditionRuntimeTests PRIVATE
        ${KIRIN_FFI_LIB}
        juce::juce_audio_formats
        juce::juce_core
        juce::juce_cryptography
        juce::juce_events
        ${KIRIN_RUST_NATIVE_LIBS}
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    if(MSVC)
        # The reference audition fixtures are automatic objects too; give the test the same reserve
        # as KirinUiRenderContractTests so a Windows-only overflow cannot hide a contract result.
        target_link_options(KirinReferenceAuditionRuntimeTests PRIVATE "/STACK:8388608")
    endif()
    if(APPLE)
        # Exercise the production status row with the actual two-cycle V resume fixture.
        target_sources(KirinReferenceAuditionRuntimeTests PRIVATE
            src/HyphaReferenceStatusModel.cpp src/HyphaReferenceStages.cpp src/HyphaReferenceCueText.cpp)
    endif()
    include(cmake/ReferenceSwitchTests.cmake)
    add_test(NAME kirin_reference_audition_runtime
        COMMAND KirinReferenceAuditionRuntimeTests)
    include(cmake/PairPreviewTests.cmake)
    juce_add_console_app(KirinReferenceAudioPagesTests
        PRODUCT_NAME "Kirin Reference Audio Page Tests")
    target_sources(KirinReferenceAudioPagesTests PRIVATE
        tests/reference_audio_pages_test.cpp
        src/reference_audition/ReferenceAudioPages.cpp
        ${KIRIN_REFERENCE_DEVICE_IO_SOURCE}
        src/reference_audition/ReferenceVisualAudio.cpp
        src/reference_audition/ReferenceAudioPageRender.cpp
        src/reference_audition/ReferenceAuditionProtocol.cpp)
    target_compile_definitions(KirinReferenceAudioPagesTests PRIVATE
        KIRIN_REFERENCE_AUDIO_PAGES_TEST_HOOK=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_compile_options(KirinReferenceAudioPagesTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_link_libraries(KirinReferenceAudioPagesTests PRIVATE
        juce::juce_audio_formats
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_reference_audio_pages COMMAND KirinReferenceAudioPagesTests)
    include(cmake/ReferenceAudioStreamingTests.cmake)

    juce_add_console_app(KirinReferenceAuditionComponentTests
        PRODUCT_NAME "Kirin Reference Audition Component Tests")
    target_sources(KirinReferenceAuditionComponentTests PRIVATE
        ${KIRIN_HYPHA_TIME_SNAPSHOT_SOURCES}
        tests/reference_audition_component_test_main.cpp
        src/reference_audition/ReferenceAuditionProtocol.cpp
        tests/ReferenceAuditionComponentContractTest.cpp src/HyphaVersionBlindScreen.cpp src/HyphaBlindScreen.cpp

        src/HyphaCaptureHistoryAnalysis.cpp
        src/HyphaCaptureHistoryPainter.cpp
        src/HyphaCaptureHistoryTruePeak.cpp
        src/HyphaReferenceComponent.cpp src/HyphaReferenceSelection.cpp
        src/HyphaReferenceComponent.cpp src/HyphaReferenceLayout.cpp src/HyphaReferenceStatusRow.cpp src/HyphaReferenceHelp.cpp src/HyphaReferenceHoverHelp.cpp
        src/HyphaReferenceGuide.cpp
        src/HyphaReferenceControls.cpp
        src/HyphaReferenceRoles.cpp
        src/HyphaReferenceSongList.cpp
        src/HyphaReferenceBalance.cpp
        src/HyphaReferenceStatusModel.cpp
        src/HyphaReferenceStages.cpp
        src/HyphaReferenceRuntimeStatus.cpp
        src/HyphaReferenceCheckTabs.cpp
        src/HyphaReferenceCheckPage.cpp
        src/HyphaReferenceChartMenu.cpp
        src/HyphaReferencePaint.cpp
        src/HyphaReferenceNavigation.cpp
        src/HyphaReferenceAComparison.cpp
        src/HyphaReferenceCueSummary.cpp src/HyphaReferenceCueText.cpp src/HyphaReferenceCompareFacts.cpp
        src/HyphaReferenceCheckNow.cpp
        src/HyphaReferenceVersionPage.cpp
        src/HyphaReferencePreparationWatch.cpp
        src/HyphaReferenceMetricPainter.cpp
        src/HyphaReferenceVisuals.cpp
        src/HyphaReferenceCBandPlot.cpp
        src/HyphaReferenceRangeStrips.cpp
        src/reference_audition/ReferenceDynamicsRange.cpp
        src/HyphaReferenceComparisonView.cpp
        src/HyphaObservatoryButton.cpp
        src/HyphaObservatoryFrame.cpp
        src/HyphaObservatoryHistoryInteraction.cpp
        src/HyphaObservatoryLevelStrips.cpp
        src/HyphaObservatoryMetrics.cpp
        ${KIRIN_HYPHA_OBSERVATORY_MATERIAL_SOURCES}
        src/HyphaObservatoryView.cpp
        src/HyphaObservatoryVu.cpp
        src/HyphaObservatoryViewLayout.cpp
        src/HyphaObservatoryViewFooter.cpp
        src/HyphaObservatoryLiveCompare.cpp
        src/HyphaObservatoryViewState.cpp
        src/HyphaSpacePainter.cpp
        src/HyphaMeasurePainter.cpp
        src/HyphaMonoSumPainter.cpp
        src/HyphaTimeHistoryLayout.cpp
        src/HyphaTimeHistoryPainter.cpp
        src/HyphaRunSummary.cpp
        src/HyphaTypography.cpp
        src/HyphaTextStyle.cpp
        ${KIRIN_HYPHA_LANGUAGE_SOURCES}
        src/HyphaTextButton.cpp
        ${KIRIN_HYPHA_WIDGETS_SOURCE})
    target_compile_definitions(KirinReferenceAuditionComponentTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_compile_options(KirinReferenceAuditionComponentTests PRIVATE
        ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinReferenceAuditionComponentTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinReferenceAuditionComponentTests PRIVATE
        KirinHyphaData
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    include(cmake/ReferenceVisualMeasurementTest.cmake)
    kirin_reference_visual_measurement_test(KirinReferenceAuditionComponentTests)
    include(cmake/ReferenceComponentTests.cmake)
endif()

include(cmake/UpdateIntegrationTests.cmake)
include(cmake/ShellRepairTests.cmake)
include(cmake/ContentTimingTests.cmake)
include(cmake/ProductTestClock.cmake)
include(cmake/ShortcutTests.cmake)
include(cmake/ReferenceMetricTests.cmake)
include(cmake/NativeTestLibraries.cmake)
include(cmake/ReferenceBalanceAlignmentTests.cmake)
# These portable C++ regressions have no DAW, JUCE or audio-device dependency.
if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS OR KIRIN_HYPHA_BUILD_AUDIO_TRANSPARENCY_TESTS)
    add_executable(KirinIsolatedReaperRate tests/isolated/ReaperReportedRate.cpp)
    add_executable(KirinIsolatedVuDelay tests/isolated/VuDelayedWallReading.cpp)
    target_compile_features(KirinIsolatedReaperRate PRIVATE cxx_std_17)
    target_compile_features(KirinIsolatedVuDelay PRIVATE cxx_std_17)
    add_test(NAME kirin_isolated_reaper_rate COMMAND KirinIsolatedReaperRate)
    add_test(NAME kirin_isolated_vu_delay COMMAND KirinIsolatedVuDelay)
    add_executable(KirinIsolatedReaperStoppedTopology tests/reaper_stopped_topology_test.cpp)
    target_compile_features(KirinIsolatedReaperStoppedTopology PRIVATE cxx_std_17)
    add_test(NAME kirin_isolated_reaper_stopped_topology COMMAND KirinIsolatedReaperStoppedTopology)
    function(kirin_add_isolated_assert_contract case target source)
        add_executable(${target} tests/isolated/${source}.cpp)
        target_compile_features(${target} PRIVATE cxx_std_17)
        target_include_directories(${target} PRIVATE src)
        # These mains use standard assert. Release must run those checks, not compile them out.
        if(MSVC)
            target_compile_options(${target} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${target} PRIVATE -UNDEBUG)
        endif()
        add_test(NAME ${case} COMMAND ${target})
    endfunction()
    include(cmake/IsolatedContracts.cmake)
    kirin_add_isolated_assert_contract(kirin_isolated_vu49_projection KirinIsolatedVu49BoundWorkerProjection Vu49BoundWorkerProjection)
    kirin_add_isolated_assert_contract(kirin_isolated_cubase_admission_stages KirinIsolatedCubaseAdmissionStages CubaseAdmissionObservationStages)
    kirin_add_isolated_assert_contract(kirin_isolated_vu_unpositioned_local KirinIsolatedVuUnpositionedLocalCadence VuUnpositionedLocalCadence)
    kirin_add_isolated_assert_contract(kirin_isolated_saved_disconnect_flag KirinIsolatedSavedDisconnectFlag SavedDisconnectFlag)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_pilot_receive_v2 KirinIsolatedProductStoppedPilotReceiveV2 ProductStoppedPilotReceiveV2)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_pilot_native_prereq_v2 KirinIsolatedProductStoppedPilotNativePrereqV2 ProductStoppedPilotNativePrereqV2)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_pilot_fenced_v2 KirinIsolatedProductStoppedPilotFencedReviewV2 ProductStoppedPilotFencedReviewV2)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_cadence_registry_v2 KirinIsolatedProductStoppedCadenceRegistryV2 ProductStoppedCadenceRegistryV2)
    kirin_add_isolated_assert_contract(kirin_isolated_confirmed_device_buffer KirinIsolatedConfirmedDeviceBuffer ConfirmedDeviceBuffer)
    kirin_add_isolated_assert_contract(kirin_isolated_measured_stopped_plan_v2 KirinIsolatedProductMeasuredStoppedPlanV2 ProductMeasuredStoppedPlanV2)
    kirin_add_isolated_assert_contract(kirin_isolated_measured_stopped_pair_input_v2 KirinIsolatedProductMeasuredStoppedPairInputV2 ProductMeasuredStoppedPairInputV2)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_cadence_wire_v2 KirinIsolatedProductStoppedCadenceWireV2 ProductStoppedCadenceWireV2)
    kirin_add_isolated_assert_contract(kirin_isolated_measured_stopped_cadence_v2 KirinIsolatedMeasuredStoppedCadenceProducerV2 MeasuredStoppedCadenceProducerV2)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_pilot_handoff_v2 KirinIsolatedProductStoppedPilotAuthorizedHandoffV2 ProductStoppedPilotAuthorizedHandoffV2)
    kirin_add_isolated_assert_contract(kirin_isolated_held_format_timer KirinIsolatedHeldFormatTimerResources HeldFormatTimerResources)
    kirin_add_isolated_assert_contract(kirin_isolated_mac_diagnostic_buffer_cache KirinIsolatedMacDiagnosticBufferCache MacDiagnosticBufferCache)
    kirin_add_isolated_assert_contract(kirin_isolated_time_page_state KirinIsolatedTimePageState TimePageStateContract)
    kirin_add_isolated_assert_contract(kirin_isolated_windows_host_identity_probe KirinIsolatedWindowsHostIdentityProbe WindowsHostIdentityProbeCadence)
    add_executable(KirinIsolatedPostAppCurrentLevelText tests/PostAppReceiptTextTest.cpp)
    target_compile_features(KirinIsolatedPostAppCurrentLevelText PRIVATE cxx_std_17)
    target_compile_options(KirinIsolatedPostAppCurrentLevelText PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_post_app_current_level_text COMMAND KirinIsolatedPostAppCurrentLevelText)
    kirin_add_isolated_assert_contract(kirin_isolated_blind_revealed_gain_order KirinIsolatedBlindRevealedGainOrder BlindRevealedGainOrder)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_time_history KirinIsolatedStoppedTimeHistory StoppedTimeHistory)
    target_sources(KirinIsolatedStoppedTimeHistory PRIVATE src/HyphaTimeSnapshotPresentation.cpp)
    target_include_directories(KirinIsolatedStoppedTimeHistory PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    kirin_add_isolated_assert_contract(kirin_isolated_measure_stop_reason_feedback KirinIsolatedMeasureStopReasonFeedback MeasureAdmissionFeedback)
    kirin_add_isolated_assert_contract(kirin_isolated_auto_result_scope KirinIsolatedAutoResultScope AutoResultContext)
    kirin_add_isolated_assert_contract(kirin_isolated_auto_end_reason KirinIsolatedAutoEndReason AutoEndReason)
    kirin_add_isolated_assert_contract(kirin_isolated_witness_diagnosis KirinIsolatedWitnessDiagnosis WitnessDiagnosis)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_pair_threads KirinIsolatedStoppedPairThreads StoppedPairThreads)
    target_link_libraries(KirinIsolatedStoppedPairThreads PRIVATE juce::juce_audio_basics)
    target_include_directories(KirinIsolatedStoppedPairThreads PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinIsolatedWitnessDiagnosis PRIVATE juce::juce_core)
    target_include_directories(KirinIsolatedWitnessDiagnosis PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinIsolatedAutoEndReason PRIVATE juce::juce_core)
    kirin_add_isolated_assert_contract(kirin_isolated_auto_cpu_window_count KirinIsolatedAutoCpuWindowCount AutoCpuWindowCount)
    kirin_add_isolated_assert_contract(kirin_isolated_auto_load_window KirinIsolatedAutoLoadWindow AutoLoadWindow)
    target_include_directories(KirinIsolatedAutoLoadWindow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_sources(KirinIsolatedAutoLoadWindow PRIVATE ${KIRIN_HYPHA_LANGUAGE_SOURCES})
    target_link_libraries(KirinIsolatedAutoLoadWindow PRIVATE juce::juce_graphics)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_cadence_idle KirinIsolatedStoppedCadenceIdle ObserveStoppedCadenceIdle)
    kirin_add_isolated_assert_contract(kirin_isolated_measure_feedback_mode KirinIsolatedMeasureFeedbackMode MeasureCurrentModeFeedback)
    kirin_add_isolated_assert_contract(kirin_isolated_device_buffer_offer KirinIsolatedDeviceBufferOffer ConfirmedBufferOfferScope)
    target_include_directories(KirinIsolatedDeviceBufferOffer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinIsolatedDeviceBufferOffer PRIVATE juce::juce_core)
    kirin_add_isolated_assert_contract(kirin_isolated_auto_result_heading KirinIsolatedAutoResultHeading AutoResultHeadingReview)
    kirin_add_isolated_assert_contract(kirin_isolated_app_display_name_line KirinIsolatedAppDisplayNameLine ReferenceAppDisplayNameLine)
    kirin_add_isolated_assert_contract(kirin_isolated_u07_receipt_coverage KirinIsolatedU07ReceiptCoverage U07CaptureReceiptCoverage)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_vst_notice KirinIsolatedStoppedVstNotice StoppedVstNotice)
    target_include_directories(KirinIsolatedStoppedVstNotice PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinIsolatedStoppedVstNotice PRIVATE juce::juce_core)
    kirin_add_isolated_assert_contract(kirin_isolated_current_format_notice KirinIsolatedCurrentFormatNotice CurrentFormatNoticePriority)
    kirin_add_isolated_assert_contract(kirin_isolated_post_helper_quiesce_shutdown KirinIsolatedPostHelperQuiesceShutdown PostHelperQuiesceShutdown)
    kirin_add_isolated_assert_contract(kirin_isolated_win_app_capture_terminal KirinIsolatedWinAppCaptureTerminal WinAppCaptureTerminal)
    kirin_add_isolated_assert_contract(kirin_isolated_post_helper_idle_wait KirinIsolatedPostHelperIdleWait PostHelperIdleWait)
    kirin_add_isolated_assert_contract(kirin_isolated_reaper_direct_send KirinIsolatedReaperDirectSend ReaperDirectSend)
    kirin_add_isolated_assert_contract(kirin_isolated_reaper_sole_way_out KirinIsolatedReaperSoleWayOut ReaperSoleWayOut)
    target_link_libraries(KirinIsolatedReaperSoleWayOut PRIVATE juce::juce_core)
    kirin_add_isolated_assert_contract(kirin_isolated_reaper_stopped_host_alias KirinIsolatedReaperStoppedHostAlias ReaperStoppedHostAlias)
    kirin_add_isolated_assert_contract(kirin_isolated_measure_windows_path KirinIsolatedMeasureWindowsPath MeasureWindowsPath)
    kirin_add_isolated_assert_contract(kirin_isolated_sonar_diagnostic_label KirinIsolatedSonarDiagnosticLabel SonarDiagnosticLabel)
    add_executable(KirinIsolatedLiveCompareFreshPeak tests/LiveCompareFreshPeakTest.cpp)
    target_compile_features(KirinIsolatedLiveCompareFreshPeak PRIVATE cxx_std_17)
    target_include_directories(KirinIsolatedLiveCompareFreshPeak PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_options(KirinIsolatedLiveCompareFreshPeak PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_live_compare_fresh_peak COMMAND KirinIsolatedLiveCompareFreshPeak)
    add_executable(KirinIsolatedReferenceMatchBasis tests/ReferenceMatchBasisTest.cpp)
    target_compile_features(KirinIsolatedReferenceMatchBasis PRIVATE cxx_std_17)
    target_include_directories(KirinIsolatedReferenceMatchBasis PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_options(KirinIsolatedReferenceMatchBasis PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_reference_match_basis COMMAND KirinIsolatedReferenceMatchBasis)
    add_executable(KirinIsolatedSpectrumProbeSupport tests/SpectrumProbeSupportTest.cpp)
    target_compile_features(KirinIsolatedSpectrumProbeSupport PRIVATE cxx_std_17)
    target_include_directories(KirinIsolatedSpectrumProbeSupport PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_options(KirinIsolatedSpectrumProbeSupport PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_spectrum_probe_support COMMAND KirinIsolatedSpectrumProbeSupport)
    add_executable(KirinIsolatedPlaybackHostObservation tests/playback_host_observation_test.cpp)
    target_compile_features(KirinIsolatedPlaybackHostObservation PRIVATE cxx_std_17)
    target_include_directories(KirinIsolatedPlaybackHostObservation PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_options(KirinIsolatedPlaybackHostObservation PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_playback_host_observation COMMAND KirinIsolatedPlaybackHostObservation)
    add_executable(KirinIsolatedTimeLatestRunFocus tests/time_latest_value_run_focus_test.cpp)
    target_compile_features(KirinIsolatedTimeLatestRunFocus PRIVATE cxx_std_17)
    target_include_directories(KirinIsolatedTimeLatestRunFocus PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_options(KirinIsolatedTimeLatestRunFocus PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_time_latest_run_focus COMMAND KirinIsolatedTimeLatestRunFocus)
    add_executable(KirinIsolatedPlaybackIngressOwner tests/PlaybackIngressOwnerContract.cpp)
    target_compile_features(KirinIsolatedPlaybackIngressOwner PRIVATE cxx_std_17)
    target_include_directories(KirinIsolatedPlaybackIngressOwner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_compile_options(KirinIsolatedPlaybackIngressOwner PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS} $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_playback_ingress_owner COMMAND KirinIsolatedPlaybackIngressOwner)
    kirin_add_isolated_assert_contract(kirin_isolated_vu_frame_cadence KirinIsolatedVuFrameCadence VuFrameCadence)
    target_sources(KirinIsolatedVuFrameCadence PRIVATE tests/isolated/VuDispatch.cpp)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_callback_matrix KirinIsolatedStoppedCallbackMatrix StoppedCallbackMatrix)
    # This isolated observation uses the actual JUCE/FFI product headers.
    target_include_directories(KirinIsolatedStoppedCallbackMatrix PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinIsolatedStoppedCallbackMatrix PRIVATE juce::juce_core)
    target_compile_definitions(KirinIsolatedStoppedCallbackMatrix PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_USE_CURL=0)
    kirin_add_isolated_assert_contract(kirin_isolated_stopped_callback_lifecycle KirinIsolatedStoppedCallbackLifecycle StoppedCallbackLifecycle)
    target_include_directories(KirinIsolatedStoppedCallbackLifecycle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinIsolatedStoppedCallbackLifecycle PRIVATE juce::juce_core)
    target_compile_definitions(KirinIsolatedStoppedCallbackLifecycle PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_USE_CURL=0)
    add_executable(KirinIsolatedAuditPhysicalPath tests/isolated/AuditPhysicalPath.cpp)
    target_compile_features(KirinIsolatedAuditPhysicalPath PRIVATE cxx_std_17)
    target_compile_options(KirinIsolatedAuditPhysicalPath PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
    add_test(NAME kirin_isolated_audit_physical_path
        COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:KirinIsolatedAuditPhysicalPath>
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/AuditPhysicalPathFixture.cmake")
    kirin_add_isolated_assert_contract(kirin_isolated_measure_compact_inventory KirinIsolatedMeasureCompactInventory MeasureCompactInventory)
    kirin_add_isolated_assert_contract(kirin_isolated_paired_clock_worker_handoff KirinIsolatedPairedClockWorkerHandoff PairedClockWorkerHandoff)
endif()

include(cmake/AppCompareWireTests.cmake)
if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    # Portable PCM packet proof; the SDK-facing Objective-C++ target remains
    # an explicit standalone build and is not linked into shipping products.
    add_executable(hypha_app_compare_mac_packet_contract
        tools/app_compare_mac/TapFormatContractTest.cpp)
    target_compile_features(hypha_app_compare_mac_packet_contract PRIVATE cxx_std_17)
    add_test(NAME hypha_app_compare_mac_packet_contract COMMAND hypha_app_compare_mac_packet_contract)
    add_test(NAME hypha_app_compare_mac_process_identity COMMAND hypha_app_compare_mac_packet_contract --identity-only)
endif()
include(tools/app_compare_mac/HelperTarget.cmake)
include(cmake/NativeStorageGuard.cmake)
include(cmake/NativeTestTargets.cmake)
include(cmake/NativeTestLabels.cmake)

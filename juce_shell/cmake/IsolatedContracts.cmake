# Every tests/isolated/*.cpp runs in CTest. scripts/check_isolated_tests_registered.test.mjs fails
# when a new file is added without a line here, in ../CMakeLists.txt or in another cmake file.
# Included after kirin_add_isolated_assert_contract is defined.
function(kirin_add_isolated_by_name source)
    string(TOLOWER "${source}" case)
    kirin_add_isolated_assert_contract(kirin_isolated_file_${case} KirinIsolatedFile${source} ${source})
    target_compile_options(KirinIsolatedFile${source} PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinIsolatedFile${source} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
endfunction()

# Written and checked with clang. Their logic is shared by both platforms.
if(NOT MSVC)
    # Header logic only: no JUCE module, no device, no storage.
    foreach(source IN ITEMS
        AppMatchStatusDisplayLifecycle
        AutoBodyReturnPresentationReview
        AutoCurrentAndHistoricalViewContract
        AutoCurrentItemStatusContract
        AutoCurrentItemViewPollContract
        AutoEtaNominalPlanContract
        AutoLastMinuteEvidenceH544
        AutoMeasuredEtaContract
        AutoRunComparisonContract
        AutoRunComparisonIntentContract
        AutoRunComparisonProvenanceContract
        AutoStaticMeasuredPreBasisContract
        CurrentAutoItemOrdinaryPresentationContract
        FixtureAudioProgressTest
        H725RecoveryCopy
        H728ChoiceWire
        H731PrivateTree
        H732DomainCompatibility
        H734SignalPlanEditAvailability
        H737PairFixtureDeadline
        H745WinMinimizedAppPolicy
        H763_guard_samples
        H763_switch
        H764InnerNumbers
        H764PeakPower
        H764Protection
        H764StatusCopy
        LogicAutoTerminalReceipt
        MacStoppedObservationHandoffMatrix
        MatchSignalNoticeContract
        MeasureBackupCatalogContract
        MeasureLoadCaptionContract
        MeasureUnsupportedCopy
        MeasuredStoppedProcessingWindow
        N1707LoopStatus
        N1708ChainFooterCadence
        N1708VuNumericCadence
        N1732DeviceBufferChoice
        N1738SoundDeltaTruth
        N1742Buffer
        N1742Cadence
        N1743DawWitness
        N1745GainRamp
        N1745Transition
        N1745TransitionStorm
        N1746RecordWindow
        N1746StateFieldFuzz
        N1747EtaBounds
        N1747TerrainBounds
        N1747TerrainParity
        N1748SignalAbi
        ProductStoppedMacPlanEntryV2
        ProductStoppedPlanEntryV2
        N1750DisplayBoundary
        N1875ChannelReason
        ProToolsAdmissionLabel
        ProductPilotMacPlanV2
        ProductPilotOriginV2
        ReferenceAppPickerGuide
        SignalDoneGeometryContract
        StoppedObservationHandoffProposal
        UnconfirmedTransportNoticeContract
        WinAppReaderFenceWait
        WindowsStoppedBufferProof)
        kirin_add_isolated_by_name(${source})
    endforeach()
    # These read the JUCE headers of the product.
    foreach(source IN ITEMS
        CubaseStoppedGeometryBothPlatforms
        H763_midrate
        H763_nonfinite
        H763_rates
        N1740RateBufferChannelMatrix
        N1742Lifecycle
        N1742ReasonPriority
        N1742WitnessGeometrySingle
        N1745TrackingRamp
        StoppedAuMeasurePolling)
        kirin_add_isolated_by_name(${source})
        target_link_libraries(KirinIsolatedFile${source} PRIVATE juce::juce_core)
        target_compile_definitions(KirinIsolatedFile${source} PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_USE_CURL=0)
    endforeach()
    if(APPLE)
        # Measures the real system font, so it needs the text frameworks itself.
        kirin_add_isolated_by_name(AutoCurrentItemTextContract)
        target_link_libraries(KirinIsolatedFileAutoCurrentItemTextContract PRIVATE "-framework CoreText" "-framework CoreFoundation")
    endif()
    kirin_add_isolated_by_name(AaxMonoReportedGroups)
    target_sources(KirinIsolatedFileAaxMonoReportedGroups PRIVATE src/live_compare/LiveCompareAaxGroup.cpp)
    kirin_add_isolated_by_name(N1743QueueFormat)
    target_include_directories(KirinIsolatedFileN1743QueueFormat PRIVATE tools/app_compare_mac)
    # static_assert only: compiling them is the check.
    add_library(KirinIsolatedCompileOnly OBJECT
        tests/isolated/AutoComparisonTopFiveContract.cpp
        tests/isolated/NamedCompareTransportFreshnessContract.cpp
        tests/isolated/NamedMatchCurrentPreparationPriorityContract.cpp)
    target_compile_features(KirinIsolatedCompileOnly PRIVATE cxx_std_17)
    target_compile_options(KirinIsolatedCompileOnly PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_include_directories(KirinIsolatedCompileOnly PRIVATE src)
    # Tools that take files on the command line, run by hand: MeasureJapaneseLineBreak, N1848AppLimiterInputOutput.
endif()

# Standalone CPU/ownership tests, also included by the existing UI-test CI configuration.
# The runtime and ordinary resize suites already cover these cases in the regular inventory.
option(KIRIN_HYPHA_FOCUSED_WAIT_TESTS "Also expose individual Reference waiting cases" OFF)
option(KIRIN_HYPHA_BUILD_LOCAL_BLIND_TESTS "Build local PRE/POST Blind runtime contracts" OFF)
option(KIRIN_HYPHA_TIMING_PRODUCT_DIAGNOSTIC "Trace RT-owned clocks in the non-shipping timing fixture (Clang/macOS only)" OFF)
if(KIRIN_HYPHA_BUILD_LOCAL_BLIND_TESTS OR KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    include(${CMAKE_CURRENT_LIST_DIR}/LocalBlindPortable.cmake)
    kirin_add_local_blind_portable_contracts("${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(KirinLocalBlindPreparationTests
        tests/local_blind_preparation_test.cpp src/local_blind/LocalBlindPreparation.cpp
        src/local_blind/LocalBlindProductSession.cpp src/local_blind/LocalBlindTrial.cpp)
    target_compile_features(KirinLocalBlindPreparationTests PRIVATE cxx_std_17)
    target_compile_options(KirinLocalBlindPreparationTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_link_libraries(KirinLocalBlindPreparationTests PRIVATE Threads::Threads)
    target_include_directories(KirinLocalBlindPreparationTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_link_libraries(KirinLocalBlindPreparationTests PRIVATE ${KIRIN_FFI_LIB} ${KIRIN_RUST_NATIVE_LIBS})
    if(TARGET KirinHyphaRustFFI)
        add_dependencies(KirinLocalBlindPreparationTests KirinHyphaRustFFI)
    endif()
    if(APPLE)
        target_link_libraries(KirinLocalBlindPreparationTests PRIVATE "-framework Security" "-framework CoreFoundation")
    endif()
    add_test(NAME kirin_local_blind_preparation COMMAND KirinLocalBlindPreparationTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav")
    set_tests_properties(kirin_local_blind_preparation
        PROPERTIES TIMEOUT 120)

    juce_add_console_app(KirinLocalBlindCaptureServiceTests
        PRODUCT_NAME "Kirin Local Blind Capture Service Tests")
    target_sources(KirinLocalBlindCaptureServiceTests PRIVATE
        tests/local_blind_capture_service_test.cpp
        src/local_blind/LocalBlindCaptureService.cpp
        src/local_blind/CapturePairComparison.cpp)
    target_compile_definitions(KirinLocalBlindCaptureServiceTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(KirinLocalBlindCaptureServiceTests PRIVATE
        juce::juce_core Threads::Threads
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    add_test(NAME kirin_local_blind_capture_service
        COMMAND KirinLocalBlindCaptureServiceTests)
    set_tests_properties(kirin_local_blind_capture_service PROPERTIES TIMEOUT 120)

    add_executable(KirinLocalBlindCapturePairComparisonTests
        tests/capture_pair_comparison_test.cpp
        src/local_blind/CapturePairComparison.cpp)
    target_compile_features(KirinLocalBlindCapturePairComparisonTests PRIVATE cxx_std_17)
    target_compile_options(KirinLocalBlindCapturePairComparisonTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    add_test(NAME kirin_local_blind_capture_pair_comparison
        COMMAND KirinLocalBlindCapturePairComparisonTests)
    set_tests_properties(kirin_local_blind_capture_pair_comparison PROPERTIES TIMEOUT 120)

    add_executable(KirinLocalBlindPdcValidationDelayTests
        tests/pdc_validation_delay/fixed_validation_delay_test.cpp)
    target_compile_features(KirinLocalBlindPdcValidationDelayTests PRIVATE cxx_std_17)
    target_compile_options(KirinLocalBlindPdcValidationDelayTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    add_test(NAME kirin_local_blind_pdc_validation_delay
        COMMAND KirinLocalBlindPdcValidationDelayTests)
    set_tests_properties(kirin_local_blind_pdc_validation_delay PROPERTIES TIMEOUT 120)

    add_executable(KirinLocalBlindProductTests tests/local_blind_product_test.cpp)
    if(APPLE)
        target_sources(KirinLocalBlindProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLocalBlindProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLocalBlindProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLocalBlindProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLocalBlindProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLocalBlindProductTests PRIVATE KirinHyphaPOST
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_local_blind_product COMMAND KirinLocalBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav")
    add_test(NAME kirin_local_blind_product_track COMMAND KirinLocalBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --track-mono)
    add_test(NAME kirin_local_blind_product_aax COMMAND KirinLocalBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --aax)
    add_test(NAME kirin_local_blind_product_aax_track COMMAND KirinLocalBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --aax --track-mono)
    # REAPER and Cubase (ASIO-Guard) play ordinary VST3 tracks as prefetch: capture and BLIND must start.
    add_test(NAME kirin_local_blind_product_prefetch COMMAND KirinLocalBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --prefetch)
    set_tests_properties(kirin_local_blind_product_prefetch PROPERTIES TIMEOUT 90)
    set_tests_properties(kirin_local_blind_product kirin_local_blind_product_track
        kirin_local_blind_product_aax kirin_local_blind_product_aax_track PROPERTIES TIMEOUT 90)

    # Live compare PIN to Blind (INV-LC15) and the offset warning, end to end through the live ring
    # of each platform (POSIX shared memory on macOS, a named section on Windows).
    add_executable(KirinLiveComparePinProductTests tests/live_compare_pin_product_test.cpp)
    add_executable(KirinLiveBlindProductTests tests/live_blind_product_test.cpp)
    add_executable(KirinLiveTimingProductTests tests/live_compare_timing_product_test.cpp)
    if(APPLE)
        target_sources(KirinLiveTimingProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveTimingProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveTimingProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    if(KIRIN_HYPHA_TIMING_PRODUCT_DIAGNOSTIC)
        if(NOT APPLE OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            message(FATAL_ERROR "Timing product diagnostic requires Clang on macOS")
        endif()
        # Never pass access-control relaxation or instrumentation to a product target.
        target_compile_options(KirinLiveTimingProductTests PRIVATE -fno-access-control)
        target_compile_definitions(KirinLiveTimingProductTests PRIVATE KIRIN_HYPHA_TIMING_PRODUCT_DIAGNOSTIC=1)
    endif()
    target_compile_definitions(KirinLiveTimingProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveTimingProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveTimingProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    add_test(NAME kirin_live_timing_product COMMAND KirinLiveTimingProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav")
    set_tests_properties(kirin_live_timing_product PROPERTIES TIMEOUT 90)
    # Clock policy, startup-hole injection and atomic PCM receipts are portable. Optional
    # macOS tracing adds observations only; it must not turn product tests on or supply proof.
    add_test(NAME kirin_live_initial_loop_product COMMAND KirinLiveTimingProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --initial-loop)
    set_tests_properties(kirin_live_initial_loop_product PROPERTIES TIMEOUT 90)
    # Chain timing end to end: the real processors and ring against the synthetic host's own gap.
    add_executable(KirinLiveChainTimingProductTests tests/chain_timing_product_test.cpp)
    if(APPLE)
        target_sources(KirinLiveChainTimingProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveChainTimingProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveChainTimingProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveChainTimingProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveChainTimingProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveChainTimingProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    add_test(NAME kirin_live_chain_timing_product COMMAND KirinLiveChainTimingProductTests)
    set_tests_properties(kirin_live_chain_timing_product PROPERTIES TIMEOUT 90)
    add_executable(KirinLiveRecoveryProductTests tests/live_compare_recovery_product_test.cpp)
    add_executable(KirinLiveReentryProductTests tests/live_compare_reentry_product_test.cpp tests/reference_rt_probe.cpp)
    if(APPLE)
        target_sources(KirinLiveReentryProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveReentryProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveReentryProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveReentryProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveReentryProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveReentryProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    foreach(scenario IN ITEMS stop seek clock restore end blind-stop compensation seek-odd pending-odd proof-odd pair-clear pair-set clock-blind preparing-clock preparing-stop reuse pending-end restore-blind failure-named preparing-dc preparing-content preparing-seek match-span-restart match-span-compensation)
        add_test(NAME kirin_live_reentry_${scenario}_product COMMAND KirinLiveReentryProductTests
            "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" ${scenario})
        set_tests_properties(kirin_live_reentry_${scenario}_product PROPERTIES TIMEOUT 60)
    endforeach()
    if(APPLE)
        target_sources(KirinLiveRecoveryProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveRecoveryProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveRecoveryProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveRecoveryProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveRecoveryProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveRecoveryProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    # One part per item, with time for the fixture and slower native hosts.
    foreach(part_budget IN ITEMS presentation:30 notices:120 host:45 choice:180 trace:60)
        string(REPLACE ":" ";" part_budget "${part_budget}")
        list(GET part_budget 0 part)
        list(GET part_budget 1 budget)
        add_test(NAME kirin_live_recovery_${part}_product COMMAND KirinLiveRecoveryProductTests ${part})
        set_tests_properties(kirin_live_recovery_${part}_product PROPERTIES TIMEOUT ${budget})
    endforeach()
    add_executable(KirinLiveCompareProcessorBenchmark
        tests/live_compare_processor_benchmark.cpp tests/reference_rt_probe.cpp)
    if(APPLE)
        target_sources(KirinLiveCompareProcessorBenchmark PRIVATE tests/BlindProductMacRunLoop.mm)
        add_library(KirinProcessorHeapProbe SHARED tests/ProcessorHeapProbeMac.cpp)
        target_compile_features(KirinProcessorHeapProbe PRIVATE cxx_std_17)
        target_link_libraries(KirinProcessorHeapProbe PRIVATE Threads::Threads juce::juce_recommended_warning_flags)
        target_link_libraries(KirinLiveCompareProcessorBenchmark PRIVATE KirinProcessorHeapProbe)
    endif()
    target_compile_features(KirinLiveCompareProcessorBenchmark PRIVATE cxx_std_17)
    target_compile_options(KirinLiveCompareProcessorBenchmark PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveCompareProcessorBenchmark PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveCompareProcessorBenchmark PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveCompareProcessorBenchmark PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    foreach(frames IN ITEMS 64 128 256 512)
        add_test(NAME kirin_live_processor_cpu_${frames} COMMAND KirinLiveCompareProcessorBenchmark ${frames})
        set_tests_properties(kirin_live_processor_cpu_${frames} PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE LABELS "processor-cpu")
    endforeach()
    if(APPLE)
        target_sources(KirinLiveBlindProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveBlindProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveBlindProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveBlindProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveBlindProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveBlindProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    add_test(NAME kirin_live_blind_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav")
    add_test(NAME kirin_maximum_peak_resume_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --maximum-peak-resume-only)
    set_tests_properties(kirin_maximum_peak_resume_product PROPERTIES TIMEOUT 90)
    add_test(NAME kirin_candidate_post_prepare_start_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --candidate-post-prepare-start-only)
    set_tests_properties(kirin_candidate_post_prepare_start_product PROPERTIES TIMEOUT 60)
    add_test(NAME kirin_candidate_tail_all_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --candidate-tail-all-only)
    set_tests_properties(kirin_candidate_tail_all_product PROPERTIES TIMEOUT 90)
    add_test(NAME kirin_candidate_tail_pair_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --candidate-tail-pair-only)
    set_tests_properties(kirin_candidate_tail_pair_product PROPERTIES TIMEOUT 90)
    add_test(NAME kirin_candidate_tail_loop_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --candidate-tail-loop-only)
    set_tests_properties(kirin_candidate_tail_loop_product PROPERTIES TIMEOUT 90)
    add_test(NAME kirin_live_blind_reuse_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --reuse)
    set_tests_properties(kirin_live_blind_reuse_product PROPERTIES TIMEOUT 170)
    # The same LIVE listen, MATCH and BLIND on a prefetch VST3 host.
    add_test(NAME kirin_live_blind_reuse_prefetch_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --reuse-prefetch)
    set_tests_properties(kirin_live_blind_reuse_prefetch_product PROPERTIES TIMEOUT 170)
    # An Intel Mac reached the end of the Cubase cases at the 900 s cutoff.
    # The 35 remaining loop cases alone cover 2190 s of simulated playback
    # before setup, seeks and the final BLIND. Keep all scenario deadlines.
    if(APPLE)
        set_tests_properties(kirin_live_blind_product PROPERTIES TIMEOUT 3600)
    else()
        set_tests_properties(kirin_live_blind_product PROPERTIES TIMEOUT 900)
    endif()
    add_test(NAME kirin_live_blind_loop_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --loop)
    # 100 real-time named PRE laps + 100 real-time Blind laps, plus setup/END assertions.
    set_tests_properties(kirin_live_blind_loop_product PROPERTIES TIMEOUT 250)
    # A deliberate 1.1 s stall during that LOOP: POST continues, the cause is given, END works.
    add_test(NAME kirin_live_blind_loop_stall_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --loop-stall)
    set_tests_properties(kirin_live_blind_loop_stall_product PROPERTIES TIMEOUT 170)
    add_test(NAME kirin_live_blind_fault_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --fault)
    set_tests_properties(kirin_live_blind_fault_product PROPERTIES TIMEOUT 90)
    foreach(fault IN ITEMS gap content stop)
        add_test(NAME kirin_live_blind_fault_${fault}_product COMMAND KirinLiveBlindProductTests
            "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --fault-${fault})
        set_tests_properties(kirin_live_blind_fault_${fault}_product PROPERTIES TIMEOUT 90)
    endforeach()
    add_test(NAME kirin_live_blind_approval_product COMMAND KirinLiveBlindProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --approval)
    set_tests_properties(kirin_live_blind_approval_product PROPERTIES TIMEOUT 90)
    # R-12 approved A lowering through the POST processor. macOS only: the sandbox moves HOME, which
    # both the Rust storage and JUCE's home folder follow; on Windows JUCE's local app data does not.
    if(APPLE)
        add_executable(KirinReferenceLowerAProductTests tests/reference_lower_a_product_test.cpp
            tests/BlindProductMacRunLoop.mm tests/reference_rt_probe.cpp)
        target_compile_features(KirinReferenceLowerAProductTests PRIVATE cxx_std_17)
        target_compile_options(KirinReferenceLowerAProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
        target_compile_definitions(KirinReferenceLowerAProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
        target_include_directories(KirinReferenceLowerAProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
        target_link_libraries(KirinReferenceLowerAProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
        add_test(NAME kirin_reference_lower_a_product COMMAND KirinReferenceLowerAProductTests
            "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav")
        add_test(NAME kirin_reference_lower_a_double_product COMMAND KirinReferenceLowerAProductTests
            "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" --double-precision)
        set_tests_properties(kirin_reference_lower_a_product kirin_reference_lower_a_double_product PROPERTIES TIMEOUT 360)
        # LISTEN while REF plays B: the request, the actual output and the display.
        add_executable(KirinReferenceListenProductTests tests/reference_listen_product_test.cpp
            tests/BlindProductMacRunLoop.mm)
        target_compile_features(KirinReferenceListenProductTests PRIVATE cxx_std_17)
        target_compile_options(KirinReferenceListenProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
        target_compile_definitions(KirinReferenceListenProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
        target_include_directories(KirinReferenceListenProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
        target_link_libraries(KirinReferenceListenProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
        add_test(NAME kirin_reference_listen_product COMMAND KirinReferenceListenProductTests)
        add_test(NAME kirin_reference_initial_source_product COMMAND KirinReferenceListenProductTests --initial-source-only)
        add_executable(KirinInitialSourcePhaseWaitTests tests/initial_source_phase_wait_test.cpp)
        target_compile_features(KirinInitialSourcePhaseWaitTests PRIVATE cxx_std_17)
        target_compile_definitions(KirinInitialSourcePhaseWaitTests PRIVATE KIRIN_HYPHA_TEST_WALL_CLOCK=1)
        add_test(NAME kirin_reference_initial_source_phase_wait COMMAND KirinInitialSourcePhaseWaitTests)
        set_tests_properties(kirin_reference_initial_source_phase_wait PROPERTIES TIMEOUT 90)
        set_tests_properties(kirin_reference_listen_product PROPERTIES TIMEOUT 90)
        # 16 real-time cases, each waiting for a source to verify and retry: slow CI hosts need longer.
        set_tests_properties(kirin_reference_initial_source_product PROPERTIES TIMEOUT 240)
    endif()
    add_executable(KirinLiveCompareLifecycleTests tests/live_compare_lifecycle_product_test.cpp)
    if(APPLE)
        target_sources(KirinLiveCompareLifecycleTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveCompareLifecycleTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveCompareLifecycleTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveCompareLifecycleTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveCompareLifecycleTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveCompareLifecycleTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    foreach(scenario IN ITEMS restore-active restore-invalid restore-preparing restore-approval
        held finishing out-of-range reuse-held restore-matched-listen)
        add_test(NAME kirin_live_lifecycle_${scenario} COMMAND KirinLiveCompareLifecycleTests
            "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav" ${scenario})
        set_tests_properties(kirin_live_lifecycle_${scenario} PROPERTIES TIMEOUT 60)
    endforeach()
    if(APPLE)
        target_sources(KirinLiveComparePinProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveComparePinProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveComparePinProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveComparePinProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveComparePinProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveComparePinProductTests PRIVATE KirinHyphaPOST
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_live_compare_pin_product COMMAND KirinLiveComparePinProductTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../test_signals/S-1_1kHz_sine_m6dBFS_10s.wav")
    set_tests_properties(kirin_live_compare_pin_product PROPERTIES TIMEOUT 90)

    # The content-offset warning and the hold on a latency jump (INV-LC7, LC10), end to end.
    add_executable(KirinLiveCompareOffsetProductTests tests/live_compare_offset_product_test.cpp)
    if(APPLE)
        target_sources(KirinLiveCompareOffsetProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveCompareOffsetProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveCompareOffsetProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveCompareOffsetProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveCompareOffsetProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveCompareOffsetProductTests PRIVATE KirinHyphaPOST
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_live_compare_offset_product COMMAND KirinLiveCompareOffsetProductTests)
    set_tests_properties(kirin_live_compare_offset_product PROPERTIES TIMEOUT 90)

    # AAX mono: a mono track's PRE and POST compare; a multi-mono set never does (INV-LC9).
    add_executable(KirinLiveCompareAaxGroupProductTests tests/live_compare_aax_group_product_test.cpp)
    if(APPLE)
        target_sources(KirinLiveCompareAaxGroupProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinLiveCompareAaxGroupProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinLiveCompareAaxGroupProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinLiveCompareAaxGroupProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinLiveCompareAaxGroupProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinLiveCompareAaxGroupProductTests PRIVATE KirinHyphaPOST
        juce::juce_recommended_warning_flags)
    add_test(NAME kirin_live_compare_aax_group_product COMMAND KirinLiveCompareAaxGroupProductTests)
    set_tests_properties(kirin_live_compare_aax_group_product PROPERTIES TIMEOUT 90)

    add_executable(KirinEditorSurfaceProductTests tests/editor_surface_product_test.cpp)
    if(APPLE)
        target_sources(KirinEditorSurfaceProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinEditorSurfaceProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinEditorSurfaceProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinEditorSurfaceProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinEditorSurfaceProductTests PRIVATE
        "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinEditorSurfaceProductTests PRIVATE KirinHyphaPOST
        juce::juce_recommended_warning_flags)
    if(MSVC)
        # Same reason as KirinUiRenderContractTests: the product checks keep processor and editor
        # fixtures as automatic objects, while DAW editors are heap-owned. Windows CI overflowed the
        # default 1 MiB main stack right after "Editor reach: PASS" (0xc00000fd, 12-17 and 12-18).
        target_link_options(KirinEditorSurfaceProductTests PRIVATE "/STACK:8388608")
    endif()
    add_test(NAME kirin_editor_surface_product COMMAND KirinEditorSurfaceProductTests)
    if(KIRIN_HYPHA_FOCUSED_WAIT_TESTS)
        add_test(NAME kirin_editor_reference_room_size COMMAND KirinEditorSurfaceProductTests --reference-room-size-only)
    endif()
    # The language switch (3 sizes x 5 pages) and the two size checks are too long for the
    # surface test's limit, so they always run as five tests of the same program.
    foreach(slice language-small language-middle language-large-meters language-large-analysis resize)
        add_test(NAME kirin_editor_ordinary_${slice}
            COMMAND KirinEditorSurfaceProductTests --ordinary-editor-${slice})
        # The same limit as the surface test; they share the review picture folder.
        set_tests_properties(kirin_editor_ordinary_${slice} PROPERTIES
            TIMEOUT 360 RESOURCE_LOCK kirin_editor_layout_review)
    endforeach()
    # Every language x size cell belongs to exactly one of the tests above.
    add_executable(KirinLayoutSliceCoverage tests/isolated/N1697LayoutSliceCoverage.cpp)
    target_compile_features(KirinLayoutSliceCoverage PRIVATE cxx_std_17)
    add_test(NAME kirin_editor_layout_slice_coverage COMMAND KirinLayoutSliceCoverage)
    set(path2_full22_tsv "${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_measure/tests/fixtures/path2_full22.tsv")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path2_full22_tsv}")
    file(READ "${path2_full22_tsv}" KIRIN_PATH2_FULL22_ROWS)
    configure_file(tests/Path2Full22Rows.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/KirinPath2Full22Rows.h" @ONLY)
    target_include_directories(KirinEditorSurfaceProductTests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    add_test(NAME kirin_path2_full_post_stopped_ui
        COMMAND KirinEditorSurfaceProductTests --path2-full-stop-only)
    set_tests_properties(kirin_path2_full_post_stopped_ui PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_test(NAME kirin_path2_quick_post_stopped_ui
        COMMAND KirinEditorSurfaceProductTests --path2-quick-stop-only)
    set_tests_properties(kirin_path2_quick_post_stopped_ui PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
    add_test(NAME kirin_watch_transient_editor COMMAND KirinEditorSurfaceProductTests --watch-transient-only)
    add_test(NAME kirin_editor_queued_start_restore_product COMMAND KirinEditorSurfaceProductTests --queued-start-restore-only)
    set_tests_properties(kirin_editor_queued_start_restore_product PROPERTIES TIMEOUT 90)
    # A passing run on a virtual macOS runner has taken 239 seconds, and one a little slower was cut
    # at 240 with 46 of the 48 surface cases done. The limit is for a hang, so it leaves that room.
    set_tests_properties(kirin_editor_surface_product PROPERTIES TIMEOUT 360)
endif()

if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    add_executable(KirinAutomaticPairProductTests tests/automatic_pair_product_test.cpp)
    if(APPLE)
        target_sources(KirinAutomaticPairProductTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinAutomaticPairProductTests PRIVATE cxx_std_17)
    target_compile_options(KirinAutomaticPairProductTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinAutomaticPairProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinAutomaticPairProductTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinAutomaticPairProductTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    add_test(NAME kirin_automatic_pair_product COMMAND KirinAutomaticPairProductTests)
    set_tests_properties(kirin_automatic_pair_product PROPERTIES TIMEOUT 45)
    add_executable(KirinAutomaticPairContentionTests tests/automatic_pair_product_test.cpp)
    if(APPLE)
        target_sources(KirinAutomaticPairContentionTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinAutomaticPairContentionTests PRIVATE cxx_std_17)
    target_compile_options(KirinAutomaticPairContentionTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinAutomaticPairContentionTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>" KIRIN_HYPHA_AUTO_PAIR_CONTENTION_FIXTURE=1)
    target_include_directories(KirinAutomaticPairContentionTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinAutomaticPairContentionTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    add_test(NAME kirin_automatic_pair_contention COMMAND KirinAutomaticPairContentionTests)
    set_tests_properties(kirin_automatic_pair_contention PROPERTIES TIMEOUT 45)
endif()

if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    add_executable(KirinAutomaticPairGuardTests tests/automatic_pair_guard_test.cpp)
    if(APPLE)
        target_sources(KirinAutomaticPairGuardTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinAutomaticPairGuardTests PRIVATE cxx_std_17)
    target_compile_options(KirinAutomaticPairGuardTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinAutomaticPairGuardTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinAutomaticPairGuardTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinAutomaticPairGuardTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    add_test(NAME kirin_metric_try_read_format_lock COMMAND KirinAutomaticPairGuardTests metric-try-read-format-lock)
    set_tests_properties(kirin_metric_try_read_format_lock PROPERTIES TIMEOUT 40)
    add_test(NAME kirin_headless_watch_context_restore COMMAND KirinAutomaticPairGuardTests headless-watch-context-restore)
    set_tests_properties(kirin_headless_watch_context_restore PROPERTIES TIMEOUT 40)
    add_test(NAME kirin_restore_without_host_dirty COMMAND KirinAutomaticPairGuardTests restore-without-host-dirty)
    set_tests_properties(kirin_restore_without_host_dirty PROPERTIES TIMEOUT 40)
    add_test(NAME kirin_freq_project_state COMMAND KirinAutomaticPairGuardTests freq-project-state)
    add_test(NAME kirin_freq_mono_transition COMMAND KirinAutomaticPairGuardTests freq-mono-transition)
    set_tests_properties(kirin_freq_project_state PROPERTIES TIMEOUT 40)
    foreach(scenario multiple manual manual_retry disconnect restore owned playing listen blind record stale late menu_disconnect badge_expired badge_refresh badge_focus)
        add_test(NAME kirin_automatic_pair_${scenario} COMMAND KirinAutomaticPairGuardTests ${scenario})
        set_tests_properties(kirin_automatic_pair_${scenario} PROPERTIES TIMEOUT 40)
    endforeach()
    foreach(ordinal RANGE 33 40)
        add_test(NAME kirin_automatic_pair_many_${ordinal} COMMAND KirinAutomaticPairGuardTests many-${ordinal})
        set_tests_properties(kirin_automatic_pair_many_${ordinal} PROPERTIES TIMEOUT 120)
    endforeach()
endif()

if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    add_executable(KirinAutomaticPairOrderTests tests/automatic_pair_order_test.cpp)
    if(APPLE)
        target_sources(KirinAutomaticPairOrderTests PRIVATE tests/BlindProductMacRunLoop.mm)
    endif()
    target_compile_features(KirinAutomaticPairOrderTests PRIVATE cxx_std_17)
    target_compile_options(KirinAutomaticPairOrderTests PRIVATE ${KIRIN_SOURCE_ENCODING_ARGS})
    target_compile_definitions(KirinAutomaticPairOrderTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
    target_include_directories(KirinAutomaticPairOrderTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
    target_link_libraries(KirinAutomaticPairOrderTests PRIVATE KirinHyphaPOST juce::juce_recommended_warning_flags)
    foreach(visibility visible hidden)
        add_test(NAME kirin_automatic_pair_order_${visibility} COMMAND KirinAutomaticPairOrderTests ${visibility})
        set_tests_properties(kirin_automatic_pair_order_${visibility} PROPERTIES TIMEOUT 45)
    endforeach()
    add_test(NAME kirin_pre_track_name_list COMMAND KirinAutomaticPairOrderTests names)
    set_tests_properties(kirin_pre_track_name_list PROPERTIES TIMEOUT 90)
endif()

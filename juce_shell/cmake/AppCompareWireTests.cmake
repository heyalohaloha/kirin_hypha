if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    add_executable(KirinAppCompareFactsTests tests/AppCompareFactsTest.cpp)
    target_compile_features(KirinAppCompareFactsTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_compare_facts COMMAND KirinAppCompareFactsTests)
    add_executable(KirinAppMatchPresentationTests tests/isolated/AppMatchPresentation.cpp)
    target_compile_features(KirinAppMatchPresentationTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_match_presentation COMMAND KirinAppMatchPresentationTests)
    add_executable(KirinAppMatchStatusCopyTests tests/isolated/AppMatchStatusCopyReview.cpp)
    target_compile_features(KirinAppMatchStatusCopyTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_match_status_copy COMMAND KirinAppMatchStatusCopyTests)
    add_executable(KirinAppCompareRefOutputTests tests/AppCompareRefOutputTest.cpp tests/AppNativeDeadline.h)
    target_compile_features(KirinAppCompareRefOutputTests PRIVATE cxx_std_17)
    find_package(Threads REQUIRED)
    target_link_libraries(KirinAppCompareFactsTests PRIVATE Threads::Threads)
    # This file is read after NativeTestLibraries.cmake has pooled the product sources, so the one
    # product source these tests need is compiled once here instead of once per executable.
    add_library(KirinNativeSources_app_compare STATIC src/reference_audition/ReferenceLiveWindowLoudness.cpp)
    target_compile_features(KirinNativeSources_app_compare PRIVATE cxx_std_17)
    target_include_directories(KirinNativeSources_app_compare PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    target_include_directories(KirinAppCompareRefOutputTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    if(TARGET KirinHyphaRustFFI)
        add_dependencies(KirinAppCompareRefOutputTests KirinHyphaRustFFI)
    endif()
    target_link_libraries(KirinAppCompareRefOutputTests PRIVATE KirinNativeSources_app_compare Threads::Threads ${KIRIN_FFI_LIB} ${KIRIN_RUST_NATIVE_LIBS})
    if(APPLE)
        target_link_libraries(KirinAppCompareRefOutputTests PRIVATE "-framework CoreFoundation")
    endif()
    add_test(NAME kirin_app_compare_ref_output COMMAND KirinAppCompareRefOutputTests)
    add_executable(KirinAppSourceReplacementTests tests/AppSourceReplacementTest.cpp)
    target_compile_features(KirinAppSourceReplacementTests PRIVATE cxx_std_17)
    target_include_directories(KirinAppSourceReplacementTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
    if(TARGET KirinHyphaRustFFI)
        add_dependencies(KirinAppSourceReplacementTests KirinHyphaRustFFI)
    endif()
    target_link_libraries(KirinAppSourceReplacementTests PRIVATE KirinNativeSources_app_compare Threads::Threads ${KIRIN_FFI_LIB} ${KIRIN_RUST_NATIVE_LIBS})
    if(APPLE)
        target_link_libraries(KirinAppSourceReplacementTests PRIVATE "-framework CoreFoundation")
    endif()
    add_test(NAME kirin_app_source_replacement COMMAND KirinAppSourceReplacementTests)
    add_executable(KirinAppWaitResumeTests tests/AppWaitResumeTest.cpp)
    target_compile_features(KirinAppWaitResumeTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_wait_resume COMMAND KirinAppWaitResumeTests)
    if(APPLE)
        add_executable(KirinAppWaitPumpTests tests/AppWaitPumpTest.cpp)
        target_compile_features(KirinAppWaitPumpTests PRIVATE cxx_std_17)
        target_include_directories(KirinAppWaitPumpTests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include)
        if(TARGET KirinHyphaRustFFI)
            add_dependencies(KirinAppWaitPumpTests KirinHyphaRustFFI)
        endif()
        target_link_libraries(KirinAppWaitPumpTests PRIVATE KirinNativeSources_app_compare Threads::Threads ${KIRIN_FFI_LIB} ${KIRIN_RUST_NATIVE_LIBS}
            "-framework CoreFoundation")
        add_test(NAME kirin_app_wait_pump COMMAND KirinAppWaitPumpTests)
    endif()
    add_executable(KirinPostAppRateConverterTests tests/PostAppRateConverterTest.cpp)
    target_compile_features(KirinPostAppRateConverterTests PRIVATE cxx_std_17)
    target_link_libraries(KirinPostAppRateConverterTests PRIVATE Threads::Threads)
    add_test(NAME kirin_post_app_rate_converter COMMAND KirinPostAppRateConverterTests)
    add_executable(KirinAppCompareSmallPacketsTests tests/AppCompareSmallPacketsTest.cpp)
    target_compile_features(KirinAppCompareSmallPacketsTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_compare_ref_small_packets COMMAND KirinAppCompareSmallPacketsTests)
    add_executable(KirinAppCompareWireTests tests/AppCompareWireTest.cpp)
    target_compile_features(KirinAppCompareWireTests PRIVATE cxx_std_17)
    foreach(case IN ITEMS
            version_boundary length_boundary features_boundary session_boundary
            generation_boundary format_generation_boundary sequence_boundary first_frame_boundary
            frame_count_boundary capture_time_boundary rate_boundary layout_boundary
            pcm_length_boundary gap_boundary reject_version reject_features reject_length reject_required)
        add_test(NAME kirin_app_compare_wire_${case} COMMAND KirinAppCompareWireTests ${case})
    endforeach()
    add_executable(KirinAppCompareReceiverTests tests/AppCompareReceiverTest.cpp)
    target_compile_features(KirinAppCompareReceiverTests PRIVATE cxx_std_17)
    foreach(case IN ITEMS fail_full fail_sequence fail_stale fail_gap fail_deadline
            fail_disconnected fail_protected format_441_mono format_441_stereo
            soak_virtual_hour_reuse
            format_480_mono format_480_stereo format_960_mono format_960_stereo
            generation_before_read generation_after_read generation_before_output)
        add_test(NAME kirin_app_compare_receiver_${case} COMMAND KirinAppCompareReceiverTests ${case})
    endforeach()
    add_executable(KirinAppHelperCaptureQueueTests tools/app_compare_mac/HelperCaptureQueueTest.cpp)
    target_compile_features(KirinAppHelperCaptureQueueTests PRIVATE cxx_std_17)
    target_link_libraries(KirinAppHelperCaptureQueueTests PRIVATE Threads::Threads)
    add_test(NAME kirin_app_helper_capture_queue COMMAND KirinAppHelperCaptureQueueTests)
    add_executable(KirinWinAppPacketContinuityTests tests/isolated/WinAppPacketContinuity.cpp)
    target_compile_features(KirinWinAppPacketContinuityTests PRIVATE cxx_std_17)
    add_test(NAME kirin_win_app_packet_continuity COMMAND KirinWinAppPacketContinuityTests)
    add_executable(KirinAppCompareSyntheticTests tests/AppCompareSyntheticTest.cpp)
    target_compile_features(KirinAppCompareSyntheticTests PRIVATE cxx_std_17)
    foreach(case IN ITEMS idle permission denied no_playback valid protected interrupted stopped unsupported unknown_route
            exclude_a_only exclude_after_stop exclude_record exclude_realtime exclude_offline exclude_unknown_destination exclude_diagnostic)
        add_test(NAME kirin_app_compare_synthetic_${case} COMMAND ${CMAKE_COMMAND}
            -DPRODUCER=$<TARGET_FILE:KirinAppCompareSyntheticTests> -DCASE=${case}
            -P "${CMAKE_CURRENT_LIST_DIR}/RunAppCompareSynthetic.cmake")
    endforeach()
endif()

if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
# Portable control for the Windows APP worker admission failure.
add_executable(KirinAppWinWorkerLaunchFixture "${CMAKE_CURRENT_LIST_DIR}/../tests/app_compare/WinAppWorkerLaunchTest.cpp")
target_compile_features(KirinAppWinWorkerLaunchFixture PRIVATE cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(KirinAppWinWorkerLaunchFixture PRIVATE Threads::Threads)
add_test(NAME kirin_app_win_worker_launch COMMAND KirinAppWinWorkerLaunchFixture)
endif()

if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    # Which processes belong to the picked app: pure rules, asserted even in a Release tree.
    foreach(_family SelectedProcessFamilyTest FamilyBoundaryTest)
        add_executable(hypha_app_compare_mac_${_family} tools/app_compare_mac/${_family}.cpp)
        target_compile_features(hypha_app_compare_mac_${_family} PRIVATE cxx_std_17)
        target_compile_options(hypha_app_compare_mac_${_family} PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
        add_test(NAME hypha_app_compare_mac_${_family} COMMAND hypha_app_compare_mac_${_family})
    endforeach()
endif()

# B-12659。定義をここに置くのは、出所の関所が CMakeLists.txt の中身を照らすため。
if(KIRIN_HYPHA_BUILD_REFERENCE_AUDITION_TESTS)
    add_executable(KirinAppMonitorPeakTest tests/app_monitor_peak_test.cpp)
    target_compile_features(KirinAppMonitorPeakTest PRIVATE cxx_std_17)
    add_test(NAME kirin_app_monitor_peak COMMAND KirinAppMonitorPeakTest)
endif()

add_executable(KirinWinVolumeJournalPolicyTests tests/win_volume_journal_policy_test.cpp)
target_compile_features(KirinWinVolumeJournalPolicyTests PRIVATE cxx_std_17)
add_test(NAME kirin_app_compare_win_volume_policy COMMAND KirinWinVolumeJournalPolicyTests)

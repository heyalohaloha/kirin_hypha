if(KIRIN_HYPHA_BUILD_UI_RENDER_TESTS)
    add_executable(KirinAppCompareFactsTests tests/AppCompareFactsTest.cpp)
    target_compile_features(KirinAppCompareFactsTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_compare_facts COMMAND KirinAppCompareFactsTests)
    add_executable(KirinAppCompareRefOutputTests tests/AppCompareRefOutputTest.cpp)
    target_compile_features(KirinAppCompareRefOutputTests PRIVATE cxx_std_17)
    add_test(NAME kirin_app_compare_ref_output COMMAND KirinAppCompareRefOutputTests)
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
            format_480_mono format_480_stereo format_960_mono format_960_stereo
            generation_before_read generation_after_read generation_before_output)
        add_test(NAME kirin_app_compare_receiver_${case} COMMAND KirinAppCompareReceiverTests ${case})
    endforeach()
    add_executable(KirinAppCompareSyntheticTests tests/AppCompareSyntheticTest.cpp)
    target_compile_features(KirinAppCompareSyntheticTests PRIVATE cxx_std_17)
    foreach(case IN ITEMS idle permission denied no_playback valid protected interrupted stopped unsupported unknown_route
            exclude_a_only exclude_after_stop exclude_record exclude_realtime exclude_offline exclude_keep exclude_diagnostic)
        add_test(NAME kirin_app_compare_synthetic_${case} COMMAND ${CMAKE_COMMAND}
            -DPRODUCER=$<TARGET_FILE:KirinAppCompareSyntheticTests> -DCASE=${case}
            -P "${CMAKE_CURRENT_LIST_DIR}/RunAppCompareSynthetic.cmake")
    endforeach()
endif()

# Product fixtures must compile the processor with the test clock too. An executable-only
# definition would leave the shipping static library on steady_clock (and violate the ODR).
set(_clock_fixtures
    KirinAutomaticPairContentionTests KirinAutomaticPairGuardTests KirinEditorSurfaceProductTests
    KirinContentTimingProductTests
    KirinContentAnalysisProductTests KirinAaxAnalysisProductTests KirinReaperListenProductTests
    KirinReaperW5LinearProductTests
    KirinLiveTimingProductTests KirinLiveBlindProductTests KirinLocalBlindProductTests
    KirinLiveComparePinProductTests KirinLiveCompareOffsetProductTests
    KirinLiveCompareAaxGroupProductTests KirinLiveCompareLifecycleTests
    KirinLiveReentryProductTests KirinLiveRecoveryProductTests KirinReferenceListenProductTests)
set(_have_clock_fixture FALSE)
foreach(fixture IN LISTS _clock_fixtures)
    if(TARGET ${fixture})
        set(_have_clock_fixture TRUE)
    endif()
endforeach()
if(NOT _have_clock_fixture AND NOT TARGET KirinUpdateRuntimeIntegrationTests)
    return()
endif()

find_program(KIRIN_TEST_CARGO cargo REQUIRED)
set(_test_rust_dir "${CMAKE_CURRENT_BINARY_DIR}/test-rust")
set(_test_rust_release_dir "${_test_rust_dir}/release")
set(_test_target_args)
if(APPLE AND KIRIN_HYPHA_U07Q)
    # The qualification plug-ins use a single requested slice, which may not be
    # Cargo's host slice. Use that same triple for the separate native fixture
    # archive; the U07Q bridge and product targets must not link test symbols.
    if(NOT _q_triple MATCHES "^(x86_64|aarch64)-apple-darwin$")
        message(FATAL_ERROR "Mac U07Q native fixtures require the selected Rust triple")
    endif()
    set(_test_target_args --target "${_q_triple}")
    set(_test_rust_release_dir "${_test_rust_dir}/${_q_triple}/release")
endif()
if(WIN32)
    set(_test_ffi "${_test_rust_release_dir}/kirin_hypha_ffi.lib")
else()
    set(_test_ffi "${_test_rust_release_dir}/libkirin_hypha_ffi.a")
endif()
add_custom_target(KirinNativeTestFFI
    COMMAND ${KIRIN_TEST_CARGO} build --release --locked -p kirin_hypha_ffi
        --features native-test-support --target-dir "${_test_rust_dir}" ${_test_target_args}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.."
    BYPRODUCTS "${_test_ffi}" VERBATIM)
if(TARGET KirinHyphaRustFFI)
    add_dependencies(KirinNativeTestFFI KirinHyphaRustFFI)
endif()

# The updater's Record license test links the test FFI, never
# the shipping one. No bundle or installer consumes this archive.
if(TARGET KirinUpdateRuntimeIntegrationTests)
    get_target_property(_update_links KirinUpdateRuntimeIntegrationTests LINK_LIBRARIES)
    list(REMOVE_ITEM _update_links "${KIRIN_FFI_LIB}")
    set_property(TARGET KirinUpdateRuntimeIntegrationTests PROPERTY LINK_LIBRARIES "${_update_links};${_test_ffi}")
    add_dependencies(KirinUpdateRuntimeIntegrationTests KirinNativeTestFFI)
endif()
if(NOT _have_clock_fixture)
    return()
endif()

add_library(KirinNativeTestProcessor STATIC)
foreach(property SOURCES INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
    get_target_property(value KirinHyphaPOST ${property})
    if(value)
        set_property(TARGET KirinNativeTestProcessor PROPERTY ${property} "${value}")
    endif()
endforeach()
# The Exact 4 S PIN entry was removed from the UI. Preserve its dedicated
# regression (and the shared ring fixtures), but do not link this bridge into AU/VST3/AAX.
target_sources(KirinNativeTestProcessor PRIVATE
    src/PluginProcessorLiveComparePin.cpp
    src/live_compare/LiveComparePin.cpp)
get_target_property(_test_links KirinHyphaPOST LINK_LIBRARIES)
list(REMOVE_ITEM _test_links "${KIRIN_FFI_LIB}")
target_link_libraries(KirinNativeTestProcessor PRIVATE ${_test_links} "${_test_ffi}")
target_compile_definitions(KirinNativeTestProcessor PUBLIC
    KIRIN_HYPHA_TEST_WALL_CLOCK=1 KIRIN_HYPHA_APP_REF_TRIAL=1)
target_compile_options(KirinNativeTestProcessor PUBLIC ${KIRIN_FORCE_INCLUDE_ARGS} ${KIRIN_SOURCE_ENCODING_ARGS})
add_dependencies(KirinNativeTestProcessor HyphaBuildIdentity KirinNativeTestFFI KirinHyphaPOST)

foreach(fixture IN LISTS _clock_fixtures)
    if(TARGET ${fixture})
        get_target_property(links ${fixture} LINK_LIBRARIES)
        list(TRANSFORM links REPLACE "^KirinHyphaPOST$" "KirinNativeTestProcessor")
        set_property(TARGET ${fixture} PROPERTY LINK_LIBRARIES "${links}")
    endif()
endforeach()

add_executable(KirinProductWallClockTests tests/product_wall_clock_test.cpp)
target_compile_definitions(KirinProductWallClockTests PRIVATE KIRIN_HYPHA_TEST_WALL_CLOCK=1)
add_test(NAME kirin_product_wall_clock COMMAND KirinProductWallClockTests)
add_executable(KirinShippingWallClockTests tests/shipping_wall_clock_test.cpp)
add_test(NAME kirin_shipping_wall_clock COMMAND KirinShippingWallClockTests)
set_tests_properties(kirin_product_wall_clock kirin_shipping_wall_clock PROPERTIES TIMEOUT 30)

add_executable(KirinProcessorWallClockTests tests/processor_wall_clock_test.cpp tests/reference_rt_probe.cpp)
target_compile_definitions(KirinProcessorWallClockTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,COMPILE_DEFINITIONS>")
target_include_directories(KirinProcessorWallClockTests PRIVATE "$<TARGET_PROPERTY:KirinHyphaPOST,INCLUDE_DIRECTORIES>")
target_link_libraries(KirinProcessorWallClockTests PRIVATE KirinNativeTestProcessor juce::juce_recommended_warning_flags)
add_test(NAME kirin_processor_wall_clock COMMAND KirinProcessorWallClockTests)
add_test(NAME kirin_stopped_format_transition COMMAND KirinProcessorWallClockTests --stopped-format-transition-only)
# Desk 46 s; the hosted Mac stretches its 2 ms sleeps, and 180 s cut the last scenes off while they still ran.
set_tests_properties(kirin_stopped_format_transition PROPERTIES TIMEOUT 300)
add_test(NAME kirin_vst3_prefetch_transport COMMAND KirinProcessorWallClockTests --vst3-prefetch-only)
set_tests_properties(kirin_vst3_prefetch_transport PROPERTIES TIMEOUT 90)
add_test(NAME kirin_app_compare_ref_return_interleave COMMAND KirinProcessorWallClockTests --app-ref-return-only)
add_test(NAME kirin_app_compare_ref_processor COMMAND KirinProcessorWallClockTests --app-ref-only)
add_test(NAME kirin_app_compare_ref_no_control_locks COMMAND KirinProcessorWallClockTests --app-ref-locks-only)
add_test(NAME kirin_double_precision COMMAND KirinProcessorWallClockTests --double-precision-parity-only)
add_test(NAME kirin_double_precision_listen COMMAND KirinProcessorWallClockTests --double-precision-live-only)
set_tests_properties(kirin_processor_wall_clock kirin_double_precision kirin_double_precision_listen PROPERTIES TIMEOUT 360)

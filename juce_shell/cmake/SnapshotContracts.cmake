# The sized handshake is tested against the actual archive on each native platform.
add_executable(KirinSnapshotAbiContractTests
    tests/SnapshotAbiContractTest.cpp tests/TimeSnapshotProbe.cpp)
target_include_directories(KirinSnapshotAbiContractTests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../crates/kirin_hypha_ffi/include")
target_link_libraries(KirinSnapshotAbiContractTests PRIVATE
    "${KIRIN_FFI_LIB}" ${KIRIN_RUST_NATIVE_LIBS})
if(APPLE)
    target_link_libraries(KirinSnapshotAbiContractTests PRIVATE
        "-framework Foundation" "-framework Security")
endif()
if(TARGET KirinHyphaRustFFI)
    add_dependencies(KirinSnapshotAbiContractTests KirinHyphaRustFFI)
endif()
add_test(NAME kirin_snapshot_abi_contract COMMAND KirinSnapshotAbiContractTests)

# Display-only policy + synthetic message transport, deliberately no plug-in or FFI link.
add_executable(KirinWatchTransientViewTests tests/WatchTransientViewRequestModel.cpp)
target_compile_features(KirinWatchTransientViewTests PRIVATE cxx_std_17)
add_test(NAME kirin_watch_transient_view COMMAND KirinWatchTransientViewTests)

# Product-native synthetic before/after evidence for the 1.1.58 readability fixes.
add_test(NAME kirin_readability_fixes_visual COMMAND KirinUiRenderContractTests --readability-fixes-only)

# Keep Session coverage independently diagnosable without unrelated paint timing gates.
add_test(NAME kirin_session_coverage_diagnostic COMMAND KirinUiRenderContractTests --time-snapshot-only)

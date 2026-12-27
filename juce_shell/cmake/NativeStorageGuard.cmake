# Keep this include last: every native test, including future additions and filtered -R runs,
# requires a read-only before/after comparison of Kirin OS storage, except explicitly app-owned paths.
get_property(kirin_hypha_native_tests DIRECTORY PROPERTY TESTS)
if(kirin_hypha_native_tests)
    if(TARGET KirinHyphaPOST)
        include(${CMAKE_CURRENT_LIST_DIR}/StoragePathsTests.cmake)
        get_property(kirin_hypha_native_tests DIRECTORY PROPERTY TESTS)
    endif()
    find_program(KIRIN_HYPHA_NODE_EXECUTABLE NAMES node node.exe REQUIRED)
    add_test(NAME kirin_public_candidate_claims COMMAND "${KIRIN_HYPHA_NODE_EXECUTABLE}" --test
        "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/n1306_public_claims.test.mjs")
    set_tests_properties(kirin_public_candidate_claims PROPERTIES TIMEOUT 30)
    list(APPEND kirin_hypha_native_tests kirin_public_candidate_claims)
    add_test(NAME kirin_watch_vu_dispatch COMMAND "${KIRIN_HYPHA_NODE_EXECUTABLE}" --test
        "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/vu_dispatch.test.mjs")
    list(APPEND kirin_hypha_native_tests kirin_watch_vu_dispatch)
    set(kirin_storage_guard "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/native_storage_guard.mjs")
    set(kirin_storage_baseline "${CMAKE_CURRENT_BINARY_DIR}/real-kirin-os-before.json")
    add_test(NAME kirin_native_storage_guard_setup
        COMMAND "${KIRIN_HYPHA_NODE_EXECUTABLE}" "${kirin_storage_guard}" setup "${kirin_storage_baseline}")
    add_test(NAME kirin_native_storage_guard_cleanup
        COMMAND "${KIRIN_HYPHA_NODE_EXECUTABLE}" "${kirin_storage_guard}" cleanup "${kirin_storage_baseline}")
    add_test(NAME kirin_native_storage_guard_contract
        COMMAND "${KIRIN_HYPHA_NODE_EXECUTABLE}" --test
            "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/native_storage_guard.test.mjs"
            "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/native_storage_guard_setup_stability.test.mjs")
    list(APPEND kirin_hypha_native_tests kirin_native_storage_guard_contract)
    set_tests_properties(kirin_native_storage_guard_setup PROPERTIES
        FIXTURES_SETUP kirin_real_storage RUN_SERIAL TRUE TIMEOUT 120)
    set_tests_properties(kirin_native_storage_guard_cleanup PROPERTIES
        FIXTURES_CLEANUP kirin_real_storage RUN_SERIAL TRUE TIMEOUT 120)
    # Node bounds the entire contract at 45 seconds and cancels owned children;
    # keep the 60-second external limit for shutdown and runner cleanup.
    set_tests_properties(kirin_native_storage_guard_contract PROPERTIES
        TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    include(${CMAKE_CURRENT_LIST_DIR}/NativePathBudget.cmake)
    set_property(TEST ${kirin_hypha_native_tests} APPEND PROPERTY FIXTURES_REQUIRED kirin_real_storage)
    # Rust and JUCE Kirin OS transports follow this root. Per-test sandboxes replace it with
    # their own root and keep HOME/APPDATA/TMPDIR in the same platform layout.
    set_property(TEST ${kirin_hypha_native_tests} APPEND PROPERTY ENVIRONMENT
        "KIRIN_HYPHA_TEST_STORAGE_ROOT=${kirin_path_root}")
endif()

# A TIMEOUT only ends a hung test. Hosted runners need 1.5 to 5 times the desk time, so every declared
# limit is doubled here, once, for all platforms, except the guard's own, which match its Node limits.
# Tests without one keep CTest's own 1500 s.
get_property(kirin_timed_tests DIRECTORY PROPERTY TESTS)
foreach(kirin_timed_test IN LISTS kirin_timed_tests)
    get_test_property(${kirin_timed_test} TIMEOUT kirin_test_limit)
    if(kirin_test_limit AND kirin_test_limit LESS 1500 AND NOT kirin_timed_test MATCHES "^kirin_native_")
        math(EXPR kirin_test_limit "${kirin_test_limit} * 2")
        set_tests_properties(${kirin_timed_test} PROPERTIES TIMEOUT ${kirin_test_limit})
    endif()
endforeach()

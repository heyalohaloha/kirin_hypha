# Proposed owner-only CTest fixture entry. Not installed or invoked by HN.
# The owning test target supplies its own existing binary-tree scratch parent.
if(NOT DEFINED RECOVERY_TEST_EXECUTABLE OR
   NOT IS_ABSOLUTE "${RECOVERY_TEST_EXECUTABLE}" OR
   NOT EXISTS "${RECOVERY_TEST_EXECUTABLE}" OR
   IS_DIRECTORY "${RECOVERY_TEST_EXECUTABLE}")
    message(FATAL_ERROR "The same-source recovery worker fixture executable is missing.")
endif()
if(NOT DEFINED RECOVERY_TEST_SCRATCH_PARENT OR
   NOT IS_ABSOLUTE "${RECOVERY_TEST_SCRATCH_PARENT}" OR
   NOT IS_DIRECTORY "${RECOVERY_TEST_SCRATCH_PARENT}")
    message(FATAL_ERROR "No owner-provided recovery worker scratch parent.")
endif()
set(fixture_args)
if(DEFINED RECOVERY_TEST_CASE)
    if(NOT RECOVERY_TEST_CASE STREQUAL "independence")
        message(FATAL_ERROR "Unknown recovery fixture case.")
    endif()
    list(APPEND fixture_args "--independence")
endif()
file(REAL_PATH "${RECOVERY_TEST_SCRATCH_PARENT}" scratch_parent)
string(RANDOM LENGTH 24 ALPHABET "0123456789abcdef" suffix)
set(scratch "${scratch_parent}/n1644-${suffix}")
if(EXISTS "${scratch}" OR IS_SYMLINK "${scratch}")
    message(FATAL_ERROR "Recovery scratch collision; do not reuse an old run.")
endif()
file(MAKE_DIRECTORY "${scratch}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "KIRIN_HYPHA_TEST_STORAGE_ROOT=${scratch}"
        "${RECOVERY_TEST_EXECUTABLE}" "${scratch}" ${fixture_args}
    WORKING_DIRECTORY "${scratch}"
    TIMEOUT 60
    RESULT_VARIABLE fixture_rc
    OUTPUT_VARIABLE fixture_output
    ERROR_VARIABLE fixture_error)
message(STATUS "N1644 scratch:${scratch}")
message(STATUS "N1644 native exit:${fixture_rc}")
message("${fixture_output}")
if(NOT fixture_rc STREQUAL "0")
    message(FATAL_ERROR "N1644 native worker fixture did not pass: ${fixture_error}")
endif()
if(DEFINED RECOVERY_TEST_CASE)
    foreach(proof "pending pair not offered" "manual result not replaced" "separate history shelf")
        if(NOT fixture_output MATCHES "N1644 independence: ${proof}")
            message(FATAL_ERROR "N1644 independence is missing proof: ${proof}")
        endif()
    endforeach()
elseif(NOT fixture_output MATCHES "native N1644 positive: separate two workers, eleven-to-ten, scan, standard two-file copy")
    message(FATAL_ERROR "N1644 native worker fixture is missing its original completion proof.")
endif()

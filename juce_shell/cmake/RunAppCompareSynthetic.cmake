if(NOT DEFINED PRODUCER OR NOT DEFINED CASE)
    message(FATAL_ERROR "APP synthetic producer path and case are required")
endif()
# One anonymous in-memory pipe. PCM is never printed, saved, or uploaded.
execute_process(COMMAND "${PRODUCER}" --emit COMMAND "${PRODUCER}" --consume "${CASE}"
    RESULTS_VARIABLE statuses OUTPUT_QUIET ERROR_VARIABLE diagnostic TIMEOUT 10)
if(NOT statuses STREQUAL "0;0")
    message(FATAL_ERROR "APP fixture case ${CASE} failed: ${statuses}; ${diagnostic}")
endif()

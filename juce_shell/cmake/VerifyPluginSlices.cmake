# Verify binary flavour and every requested architecture.
if(NOT EXISTS "${HYPHA_BINARY}")
    message(FATAL_ERROR "Missing Hypha plug-in executable: ${HYPHA_BINARY}")
endif()

function(assert_plugin_flavour binary label remove_after)
    file(STRINGS "${binary}" qualification REGEX "KIRIN_U07Q_ONLY_v1|KirinU07QBridge")
    if(remove_after)
        file(REMOVE "${binary}")
    endif()
    if((HYPHA_U07Q AND NOT qualification) OR (NOT HYPHA_U07Q AND qualification))
        message(FATAL_ERROR "${label}: unexpected U07Q binary flavour")
    endif()
endfunction()

if(NOT HYPHA_MACOS)
    assert_plugin_flavour("${HYPHA_BINARY}" "${HYPHA_BINARY}" FALSE)
    return()
endif()

execute_process(COMMAND /usr/bin/lipo -archs "${HYPHA_BINARY}"
    COMMAND_ERROR_IS_FATAL ANY OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE)
separate_arguments(actual UNIX_COMMAND "${actual}")
string(REPLACE "," ";" expected "${HYPHA_ARCHS}")
if(NOT expected)
    # 指定の無い組み立ては、組み立てた機械の CPU の 1 枚になる。
    execute_process(COMMAND /usr/bin/uname -m
        COMMAND_ERROR_IS_FATAL ANY OUTPUT_VARIABLE expected OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()
list(SORT actual)
list(SORT expected)
if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "${HYPHA_BINARY}: expected slices ${expected}, got ${actual}")
endif()

list(LENGTH actual count)
if(count EQUAL 1)
    assert_plugin_flavour("${HYPHA_BINARY}" "${HYPHA_BINARY} (${actual})" FALSE)
else()
    foreach(arch IN LISTS actual)
        set(slice "${HYPHA_BINARY}.flavour.${arch}")
        execute_process(COMMAND /usr/bin/lipo -thin "${arch}" -output "${slice}" "${HYPHA_BINARY}"
            COMMAND_ERROR_IS_FATAL ANY)
        assert_plugin_flavour("${slice}" "${HYPHA_BINARY} (${arch})" TRUE)
    endforeach()
endif()

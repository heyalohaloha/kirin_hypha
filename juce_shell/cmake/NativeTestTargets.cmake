# One dependency graph lets Make/MSBuild schedule independent native targets together.
# Discover targets after registration so adding a test cannot silently omit its build.
add_custom_target(KirinNativeTests)
get_property(kirin_native_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
set(kirin_native_build_inventory "")
foreach(target IN LISTS kirin_native_targets)
    get_target_property(type ${target} TYPE)
    if(target MATCHES "^(Kirin|hypha_app_)" AND
       (type STREQUAL "EXECUTABLE" OR type STREQUAL "OBJECT_LIBRARY"))
        add_dependencies(KirinNativeTests ${target})
        string(APPEND kirin_native_build_inventory "${target}\n")
        if(WIN32 AND type STREQUAL "EXECUTABLE" AND NOT target MATCHES "_Standalone$")
            # Windows otherwise ends an uncaught exception or a fault with only an exit code.
            target_sources(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/WindowsTestCrashReason.cpp")
            # Symbols for that stack: tests only, the shipped plug-ins are not executables.
            target_compile_options(${target} PRIVATE /Z7)
            target_link_options(${target} PRIVATE /DEBUG /OPT:REF /OPT:NOICF) # NOICF keeps frame names true
            # Fixtures hold whole processors on the main stack: Windows gives 1 MB, macOS 8 MB.
            target_link_options(${target} PRIVATE /STACK:8388608)
        endif()
    endif()
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/native-build-targets-$<CONFIG>.txt"
    CONTENT "${kirin_native_build_inventory}")
if(WIN32)
    add_custom_target(KirinWindowsPreflight
        DEPENDS KirinNativeTests KirinHyphaPRE_VST3 KirinHyphaPOST_VST3)
endif()

if(NOT KIRIN_HYPHA_U07Q)
    foreach(plugin IN ITEMS KirinHyphaPRE KirinHyphaPOST)
        target_compile_definitions(${plugin} PRIVATE KIRIN_HYPHA_PRODUCT_SIGNAL_BOUNDARY=1)
        if(APPLE)
            # API_AVAILABLE classes can emit weak default-visible RTTI on Intel
            # even with hidden CXX visibility. Keep JUCE typeinfo and names local.
            foreach(format IN LISTS KIRIN_PLUGIN_FORMATS)
                target_link_options(${plugin}_${format} PRIVATE
                    "LINKER:-unexported_symbol,__ZTIN4juce*"
                    "LINKER:-unexported_symbol,__ZTSN4juce*")
            endforeach()
        endif()
    endforeach()
    return()
endif()

if(KIRIN_HYPHA_AAX_DISTRIBUTION_BUILD OR KIRIN_HYPHA_APP_REF_TRIAL)
    message(FATAL_ERROR "U07Q cannot be combined with a distribution stamp or another trial")
endif()

# Same-process host only. Different sandbox processes have disjoint
# registries and cannot construct a joint trial.
add_library(KirinU07QBridge SHARED src/u07q/Bridge.cpp)
add_dependencies(KirinU07QBridge KirinHyphaRustFFI)
target_include_directories(KirinU07QBridge PRIVATE ../crates/kirin_hypha_ffi/include)
target_link_libraries(KirinU07QBridge PRIVATE "${KIRIN_FFI_LIB}" ${KIRIN_RUST_NATIVE_LIBS})
if(APPLE)
    target_link_libraries(KirinU07QBridge PRIVATE "-framework CoreFoundation" "-framework Security")
    # Private qualification lab only. Pin the one dylib in this build directory.
    set_target_properties(KirinU07QBridge PROPERTIES MACOSX_RPATH OFF
        BUILD_WITH_INSTALL_NAME_DIR ON INSTALL_NAME_DIR "${CMAKE_CURRENT_BINARY_DIR}/u07q-host"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/u07q-host/$<0:>")
endif()
foreach(plugin IN ITEMS KirinHyphaPRE KirinHyphaPOST)
    target_sources(${plugin} PRIVATE src/u07q/Controller.cpp src/u07q/Evidence.cpp src/u07q/ProductHints.cpp)
    target_compile_definitions(${plugin} PUBLIC KIRIN_HYPHA_U07Q=1)
    target_link_libraries(${plugin} PRIVATE KirinU07QBridge)
    if(WIN32)
        foreach(format IN LISTS KIRIN_PLUGIN_FORMATS)
            # JUCE may load the new VST3 for manifest generation in POST_BUILD.
            add_dependencies(${plugin}_${format} KirinU07QBridge)
            add_custom_command(TARGET ${plugin}_${format} PRE_LINK
                COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${plugin}_${format}>"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:KirinU07QBridge>"
                    "$<TARGET_FILE_DIR:${plugin}_${format}>"
                VERBATIM)
            # PRE_LINK covers the manifest's first load. An incremental
            # bridge-only build must also refresh the bundled private DLL.
            add_custom_target(${plugin}_${format}_U07QBridgeCopy ALL
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:KirinU07QBridge>"
                    "$<TARGET_FILE_DIR:${plugin}_${format}>"
                DEPENDS KirinU07QBridge ${plugin}_${format}
                VERBATIM)
        endforeach()
    endif()
endforeach()

enable_testing()
foreach(case IN ITEMS clock taps bridge)
    add_executable(kirin_u07q_${case} tests/u07q_${case}.cpp)
    target_include_directories(kirin_u07q_${case} PRIVATE src ../crates/kirin_hypha_ffi/include)
    add_test(NAME kirin_u07q_${case} COMMAND kirin_u07q_${case})
endforeach()
target_link_libraries(kirin_u07q_bridge PRIVATE KirinU07QBridge)

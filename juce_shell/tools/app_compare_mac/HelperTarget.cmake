if(APPLE AND NOT TARGET hypha_app_helper)
    # In the shell, Clang recognises .mm as Objective-C++ via the CXX driver.
    # Enabling OBJCXX here also reclassifies JUCE's juce_core.mm in PRE/POST,
    # losing JUCE 7's CXX_VISIBILITY_PRESET and exposing var's dispatch tables
    # to other images with their own String empty storage. Only the standalone
    # helper project enables OBJCXX. Keep both builds on C++17.
    add_executable(hypha_app_helper MACOSX_BUNDLE EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_LIST_DIR}/HelperMain.mm"
        "${CMAKE_CURRENT_LIST_DIR}/SelectedProcessTap.mm")
    set(_hypha_helper_ja "${CMAKE_CURRENT_LIST_DIR}/ja.lproj/Localizable.strings")
    set_source_files_properties("${_hypha_helper_ja}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources/ja.lproj")
    target_sources(hypha_app_helper PRIVATE "${_hypha_helper_ja}")
    target_compile_options(hypha_app_helper PRIVATE -fobjc-arc)
    target_link_libraries(hypha_app_helper PRIVATE "-framework AppKit" "-framework CoreAudio")
    # A repository-owned implementation can link the current OS admission
    # source explicitly. Missing linkage keeps the product receiver disabled.
    if(TARGET hypha_app_native_admission)
        target_link_libraries(hypha_app_helper PRIVATE hypha_app_native_admission)
        target_compile_definitions(hypha_app_helper PRIVATE HYPHA_APP_NATIVE_ADMISSION_TARGET=1)
    endif()
    set(_hypha_helper_version "${PROJECT_VERSION}")
    if(NOT _hypha_helper_version)
        set(_hypha_helper_version "1.1.60")
    endif()
    set_target_properties(hypha_app_helper PROPERTIES
        OUTPUT_NAME HyphaAppHelper
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES
        OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES
        MACOSX_BUNDLE_GUI_IDENTIFIER com.kirinmastering.hypha.apphelper
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${_hypha_helper_version}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${_hypha_helper_version}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/KirinHyphaAppHelper_artefacts/Release"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/KirinHyphaAppHelper_artefacts/Release"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_LIST_DIR}/AudioCaptureInfo.plist"
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
    add_test(NAME hypha_app_helper_synthetic_smoke
        COMMAND $<TARGET_FILE:hypha_app_helper> --synthetic-smoke)
endif()

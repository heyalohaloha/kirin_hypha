if(APPLE AND NOT TARGET hypha_app_helper)
    # In the shell, Clang recognises .mm as Objective-C++ via the CXX driver.
    # Enabling OBJCXX here also reclassifies JUCE's juce_core.mm in PRE/POST,
    # losing JUCE 7's CXX_VISIBILITY_PRESET and exposing var's dispatch tables
    # to other images with their own String empty storage. Only the standalone
    # helper project enables OBJCXX. Keep both builds on C++17.
    add_executable(hypha_app_helper MACOSX_BUNDLE EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_LIST_DIR}/HelperMain.mm"
        "${CMAKE_CURRENT_LIST_DIR}/SelectedProcessTap.mm")
    target_compile_options(hypha_app_helper PRIVATE -fobjc-arc)
    target_link_libraries(hypha_app_helper PRIVATE "-framework AppKit" "-framework CoreAudio")
    set_target_properties(hypha_app_helper PROPERTIES
        OUTPUT_NAME HyphaAppHelper
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES
        OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES
        MACOSX_BUNDLE_GUI_IDENTIFIER com.kirinmastering.hypha.apphelper
        MACOSX_BUNDLE_SHORT_VERSION_STRING 1.1.60
        MACOSX_BUNDLE_BUNDLE_VERSION 1.1.60
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_LIST_DIR}/AudioCaptureInfo.plist"
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
    add_test(NAME hypha_app_helper_synthetic_smoke
        COMMAND $<TARGET_FILE:hypha_app_helper> --synthetic-smoke)
endif()

if(APPLE AND NOT TARGET hypha_app_helper)
    enable_language(OBJCXX)
    add_executable(hypha_app_helper MACOSX_BUNDLE EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_LIST_DIR}/HelperMain.mm"
        "${CMAKE_CURRENT_LIST_DIR}/SelectedProcessTap.mm")
    target_compile_options(hypha_app_helper PRIVATE -fobjc-arc)
    target_link_libraries(hypha_app_helper PRIVATE "-framework AppKit" "-framework CoreAudio")
    # A repository-owned implementation can link the current OS admission
    # source explicitly. Missing linkage keeps the product receiver disabled.
    if(TARGET hypha_app_native_admission)
        target_link_libraries(hypha_app_helper PRIVATE hypha_app_native_admission)
        target_compile_definitions(hypha_app_helper PRIVATE HYPHA_APP_NATIVE_ADMISSION_TARGET=1)
    endif()
    set_target_properties(hypha_app_helper PROPERTIES
        OUTPUT_NAME HyphaAppHelper
        OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES
        MACOSX_BUNDLE_GUI_IDENTIFIER com.kirinmastering.hypha.apphelper
        MACOSX_BUNDLE_SHORT_VERSION_STRING 1.1.60
        MACOSX_BUNDLE_BUNDLE_VERSION 1.1.60
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_LIST_DIR}/AudioCaptureInfo.plist"
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
    add_test(NAME hypha_app_helper_synthetic_smoke
        COMMAND $<TARGET_FILE:hypha_app_helper> --synthetic-smoke)
endif()

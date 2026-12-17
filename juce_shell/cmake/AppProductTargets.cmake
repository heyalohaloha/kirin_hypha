if(APPLE AND KIRIN_HYPHA_APP_REF_TRIAL)
    # Do not enable OBJCXX in the shell: it reclassifies JUCE's .mm in PRE/POST and drops
    # JUCE's hidden visibility, exporting its symbols to other images (B-10855). Clang
    # compiles .mm as Objective-C++ under the CXX language.
    add_library(hypha_mac_post_app_product_service STATIC
        "${CMAKE_CURRENT_LIST_DIR}/../src/app_compare/PostHelperMacService.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/../src/app_compare/PostAppDisplayName.mm")
    target_compile_features(hypha_mac_post_app_product_service PRIVATE cxx_std_17)
    target_include_directories(hypha_mac_post_app_product_service PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/../../crates/kirin_hypha_ffi/include")
    target_link_libraries(hypha_mac_post_app_product_service PRIVATE "-framework CoreAudio" "-framework AppKit")
    target_compile_definitions(hypha_mac_post_app_product_service PRIVATE
        HYPHA_POST_APP_PRODUCT_SERVICE_TARGET=1
        HYPHA_POST_APP_PRODUCT_VERSION="${PROJECT_VERSION}")

    add_library(hypha_app_native_admission STATIC
        "${CMAKE_CURRENT_LIST_DIR}/../tools/app_compare_mac/HelperProductNativeAdmission.mm")
    set_target_properties(hypha_app_native_admission PROPERTIES
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES
        OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_compile_options(hypha_app_native_admission PRIVATE -fobjc-arc)
    target_link_libraries(hypha_app_native_admission PRIVATE "-framework AppKit" "-framework CoreAudio")
endif()

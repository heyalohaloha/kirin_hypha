if(APPLE AND KIRIN_HYPHA_APP_REF_TRIAL)
    enable_language(OBJCXX)
    add_library(hypha_mac_post_app_product_service STATIC
        "${CMAKE_CURRENT_LIST_DIR}/../src/app_compare/PostHelperMacService.cpp")
    target_compile_features(hypha_mac_post_app_product_service PRIVATE cxx_std_17)
    target_link_libraries(hypha_mac_post_app_product_service PRIVATE "-framework CoreAudio")
    target_compile_definitions(hypha_mac_post_app_product_service PRIVATE
        HYPHA_POST_APP_PRODUCT_SERVICE_TARGET=1
        HYPHA_POST_APP_PRODUCT_VERSION="${PROJECT_VERSION}")

    add_library(hypha_app_native_admission STATIC
        "${CMAKE_CURRENT_LIST_DIR}/../tools/app_compare_mac/HelperProductNativeAdmission.mm")
    set_target_properties(hypha_app_native_admission PROPERTIES
        OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_compile_options(hypha_app_native_admission PRIVATE -fobjc-arc)
    target_link_libraries(hypha_app_native_admission PRIVATE "-framework AppKit" "-framework CoreAudio")
endif()

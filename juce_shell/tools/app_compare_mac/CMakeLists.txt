cmake_minimum_required(VERSION 3.20)
project(HyphaAppCompareMacCandidate LANGUAGES CXX)

include(CTest)
add_executable(hypha_app_compare_mac_packet_contract TapFormatContractTest.cpp)
target_compile_features(hypha_app_compare_mac_packet_contract PRIVATE cxx_std_17)
add_test(NAME hypha_app_compare_mac_packet_contract COMMAND hypha_app_compare_mac_packet_contract)
add_test(NAME hypha_app_compare_mac_process_identity COMMAND hypha_app_compare_mac_packet_contract --identity-only)

if(APPLE)
    enable_language(OBJCXX)
    # Compile-only resource boundary: this is not an app and audio cannot be started
    # by building it. The consent controller, authenticated producer and bundle
    # target are separate prerequisites before linking an executable.
    add_library(hypha_app_compare_mac_capture OBJECT SelectedProcessTap.mm)
    set_target_properties(hypha_app_compare_mac_capture PROPERTIES
        OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_compile_options(hypha_app_compare_mac_capture PRIVATE -fobjc-arc)
endif()

include(HelperTarget.cmake)
# The live QA driver is an explicit standalone-only build. Its artifact cannot
# share the product's app name or permission identity.
option(KIRIN_HYPHA_STANDALONE_APP_QA "Build the isolated legacy APP QA helper" OFF)
if(APPLE AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND KIRIN_HYPHA_STANDALONE_APP_QA)
    target_compile_definitions(hypha_app_helper PRIVATE HYPHA_APP_LEGACY_QA_TARGET=1)
    set_target_properties(hypha_app_helper PROPERTIES
        OUTPUT_NAME HyphaAppHelperQA
        MACOSX_BUNDLE_GUI_IDENTIFIER com.kirinmastering.hypha.apphelper.qa)
endif()

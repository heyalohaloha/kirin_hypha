if(APPLE)
    add_executable(KirinReferenceDeviceReader tools/reference_device_reader.cpp)
    target_compile_features(KirinReferenceDeviceReader PRIVATE cxx_std_17)
    set(KIRIN_REFERENCE_DEVICE_IO_SOURCE src/reference_audition/ReferenceDeviceIO.mm)
    list(APPEND KIRIN_REFERENCE_AUDITION_SOURCES ${KIRIN_REFERENCE_DEVICE_IO_SOURCE})
    set_source_files_properties(${KIRIN_REFERENCE_DEVICE_IO_SOURCE} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

    function(kirin_embed_device_reader wrapper)
        add_dependencies(${wrapper} KirinReferenceDeviceReader)
        set_property(TARGET ${wrapper} APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:KirinReferenceDeviceReader>")
        add_custom_command(TARGET ${wrapper} PRE_LINK
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:${wrapper}>/Contents/Helpers"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:KirinReferenceDeviceReader>"
                "$<TARGET_BUNDLE_DIR:${wrapper}>/Contents/Helpers/KirinReferenceDeviceReader"
            COMMAND /usr/bin/codesign --force --sign -
                "$<TARGET_BUNDLE_DIR:${wrapper}>/Contents/Helpers/KirinReferenceDeviceReader"
            VERBATIM)
    endfunction()
endif()

# B-376: The C ABI symbol name does not encode its argument list, so an old staticlib can link
# successfully against a newer header and fail only at runtime. For the default local path on every
# platform, always ask Cargo to refresh the release staticlib before JUCE compiles or links. Cargo's
# own dependency graph makes an unchanged build a no-op. CMake canonicalises FILEPATH cache values,
# so compare normalised absolute paths rather than the original strings (whose default contains `..`).
# Explicit universal/staticlib overrides remain owned by scripts/build_juce_universal.sh and are not
# rebuilt here.
set(_KIRIN_FFI_SELECTED_PATH "${KIRIN_FFI_LIB}")
set(_KIRIN_FFI_DEFAULT_PATH "${_KIRIN_FFI_DEFAULT}")
cmake_path(ABSOLUTE_PATH _KIRIN_FFI_SELECTED_PATH NORMALIZE
    OUTPUT_VARIABLE _KIRIN_FFI_SELECTED_ABS)
cmake_path(ABSOLUTE_PATH _KIRIN_FFI_DEFAULT_PATH NORMALIZE
    OUTPUT_VARIABLE _KIRIN_FFI_DEFAULT_ABS)
if(DEFINED HYPHA_TREE_U07Q AND NOT "${HYPHA_TREE_U07Q}" STREQUAL "${KIRIN_HYPHA_U07Q}")
    message(FATAL_ERROR "Use separate product and qualification build directories")
endif()
set(HYPHA_TREE_U07Q "${KIRIN_HYPHA_U07Q}" CACHE INTERNAL "Build tree flavour")

if(KIRIN_HYPHA_U07Q)
    if(NOT "${_KIRIN_FFI_SELECTED_ABS}" STREQUAL "${_KIRIN_FFI_DEFAULT_ABS}")
        message(FATAL_ERROR "U07Q builds own their private archive. Remove KIRIN_FFI_LIB override")
    endif()
    if(WIN32)
        if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
            OR CMAKE_GENERATOR_PLATFORM MATCHES "^[Aa][Rr][Mm]"
            OR CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^[Aa][Rr][Mm]")
            message(FATAL_ERROR "Windows U07Q requires the x64 MSVC/v143 host toolchain, not x86 or ARM64")
        endif()
        set(_q_triple x86_64-pc-windows-msvc)
        set(_q_archive kirin_hypha_ffi.lib)
    elseif(APPLE AND CMAKE_OSX_ARCHITECTURES MATCHES "^(x86_64|arm64)$")
        set(_q_triple x86_64-apple-darwin)
        if(CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
            set(_q_triple aarch64-apple-darwin)
        endif()
        set(_q_archive libkirin_hypha_ffi.a)
    else()
        message(FATAL_ERROR "U07Q requires the single slice used by the qualification host")
    endif()
    set(_q_target "${CMAKE_CURRENT_BINARY_DIR}/u07q-rust")
    set(KIRIN_FFI_LIB "${_q_target}/${_q_triple}/release/${_q_archive}")
    find_program(KIRIN_CARGO_EXECUTABLE cargo REQUIRED)
    add_custom_target(KirinHyphaRustFFI
        COMMAND "${KIRIN_CARGO_EXECUTABLE}" build --locked --release -p kirin_hypha_ffi
            --target-dir "${_q_target}" --target "${_q_triple}" --features u07q
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.."
        BYPRODUCTS "${KIRIN_FFI_LIB}" VERBATIM)
elseif("${_KIRIN_FFI_SELECTED_ABS}" STREQUAL "${_KIRIN_FFI_DEFAULT_ABS}")
    find_program(KIRIN_CARGO_EXECUTABLE cargo REQUIRED)
    add_custom_target(KirinHyphaRustFFI
        COMMAND ${KIRIN_CARGO_EXECUTABLE} build --release -p kirin_hypha_ffi --locked
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..
        BYPRODUCTS ${KIRIN_FFI_LIB}
        VERBATIM
        COMMENT "B-376: refresh kirin_hypha_ffi release staticlib before JUCE link")
endif()

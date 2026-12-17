use super::*;

#[test]
fn juce_cmake_keeps_windows_vst3_preflight_separate_from_macos_release() {
    verify_cmake_platform_split(JUCE_CMAKE).unwrap();
}

#[test]
fn preflight_accepts_crlf_checkout() {
    let crlf = JUCE_CMAKE.replace('\n', "\r\n");
    verify_cmake_platform_split(&crlf).unwrap();
    let crlf = CI_WORKFLOW.replace('\n', "\r\n");
    verify_windows_ci_job(&crlf).unwrap();
    verify_ffi_staticlib_docs(FFI_HEADER, FFI_README, FFI_CARGO_TOML).unwrap();
}

#[test]
fn preflight_rejects_au_hook_outside_the_positive_apple_branch() {
    let hook = "hypha_au_resource_usage(${TARGET})";
    for bad in [
        format!("if(APPLE)\nendif()\n{hook}"),
        format!("if(APPLE)\nelse()\n{hook}\nendif()"),
        format!("if(APPLE)\n# {hook}\nendif()"),
        format!("if(APPLE)\n{hook}\nendif()\n{hook}"),
    ] {
        assert!(verify_apple_au_resource_usage(&bad).is_err());
    }
}

#[test]
fn preflight_rejects_hardcoded_au_vst3_formats() {
    let bad = JUCE_CMAKE.replace("FORMATS ${KIRIN_PLUGIN_FORMATS}", "FORMATS AU VST3");
    let err = verify_cmake_platform_split(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("plugin formats must not be hardcoded"));
}

#[test]
fn preflight_requires_windows_staticlib_name() {
    let bad = JUCE_CMAKE.replace("kirin_hypha_ffi.lib", "libkirin_hypha_ffi.a");
    let err = verify_cmake_platform_split(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("Windows must default to the MSVC .lib"));
}

#[test]
fn preflight_requires_windows_staticlib_docs() {
    let bad_header = FFI_HEADER.replace(
        "Windows/MSVC: target/{debug,release}/kirin_hypha_ffi.lib",
        "Windows/MSVC: target/{debug,release}/libkirin_hypha_ffi.a",
    );
    let err = verify_ffi_staticlib_docs(&bad_header, FFI_README, FFI_CARGO_TOML).unwrap_err();
    assert!(err
        .to_string()
        .contains("C ABI header must document the Windows/MSVC .lib"));
}

#[test]
fn preflight_requires_macos_staticlib_docs() {
    let bad_readme = FFI_README.replace(
        "macOS/Linux:  target/{debug,release}/libkirin_hypha_ffi.a",
        "macOS/Linux:  target/{debug,release}/kirin_hypha_ffi.lib",
    );
    let err = verify_ffi_staticlib_docs(FFI_HEADER, &bad_readme, FFI_CARGO_TOML).unwrap_err();
    assert!(err
        .to_string()
        .contains("FFI README must document the macOS/Linux .a"));
}

#[test]
fn preflight_requires_cargo_staticlib_docs() {
    let bad_cargo_toml = FFI_CARGO_TOML.replace(
        "kirin_hypha_ffi.lib on Windows/MSVC",
        "libkirin_hypha_ffi.a on Windows/MSVC",
    );
    let err = verify_ffi_staticlib_docs(FFI_HEADER, FFI_README, &bad_cargo_toml).unwrap_err();
    assert!(err
        .to_string()
        .contains("FFI Cargo metadata must mention the Windows/MSVC .lib"));
}

#[test]
fn preflight_requires_msvc_force_include_flag() {
    let bad = JUCE_CMAKE.replace(
        "/FI${CMAKE_CURRENT_LIST_DIR}/src/KirinJucePluginConfig.h",
        "-include ${CMAKE_CURRENT_LIST_DIR}/src/KirinJucePluginConfig.h",
    );
    let err = verify_cmake_platform_split(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("MSVC must use /FI for the forced include header"));
}

#[test]
fn preflight_requires_msvc_utf8_source_encoding() {
    let bad = JUCE_CMAKE.replace(
        "set(KIRIN_SOURCE_ENCODING_ARGS /utf-8)",
        "set(KIRIN_SOURCE_ENCODING_ARGS)",
    );
    let err = verify_cmake_platform_split(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("MSVC must compile UTF-8 Kirin and JUCE sources as UTF-8"));
}

#[test]
fn preflight_requires_windows_rust_native_libs() {
    let bad = JUCE_CMAKE.replace(
        "set(KIRIN_RUST_NATIVE_LIBS ntdll userenv bcrypt ws2_32 advapi32)",
        "set(KIRIN_RUST_NATIVE_LIBS)",
    );
    let err = verify_cmake_platform_split(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("Windows must link Rust staticlib native system libraries"));
}

#[test]
fn preflight_rejects_unconditional_dash_include() {
    let bad = JUCE_CMAKE.replace(
        "target_compile_options(${TARGET} PUBLIC\n        ${KIRIN_FORCE_INCLUDE_ARGS}\n        ${KIRIN_SOURCE_ENCODING_ARGS})",
        "target_compile_options(${TARGET} PUBLIC\n        -include \"${CMAKE_CURRENT_LIST_DIR}/src/KirinJucePluginConfig.h\")",
    );
    let err = verify_cmake_platform_split(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("forced include must not be hardcoded"));
}

#[test]
fn preflight_requires_windows_ci_job_static_guard() {
    let bad = CI_WORKFLOW.replace(
        "cargo run -p xtask --locked -- windows-preflight",
        "cargo run -p xtask --locked -- diagnose-watch",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("Windows preflight job must run this static guard"));
}

#[test]
fn preflight_requires_windows_audio_transparency_contract() {
    let bad = CI_WORKFLOW.replace(
        "KirinAudioTransparencyContractTests",
        "KirinUiRenderContractTests",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must build the audio transparency host contract"));
}

#[test]
fn preflight_rejects_static_guard_mentioned_only_in_comment() {
    let bad = CI_WORKFLOW.replace(
        "run: cargo run -p xtask --locked -- windows-preflight",
        "# run: cargo run -p xtask --locked -- windows-preflight\n        run: cargo run -p xtask --locked -- diagnose-watch",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("Windows preflight job must run this static guard"));
}

#[test]
fn preflight_requires_windows_artifact_presence_check() {
    let bad = CI_WORKFLOW.replace("Test-Path -LiteralPath $bundle", "Write-Host $bundle");
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must fail when a VST3 artifact path is missing"));
}

#[test]
fn preflight_requires_windows_binary_presence_check() {
    let bad = CI_WORKFLOW.replace(
        "Test-Path -LiteralPath $binary -PathType Leaf",
        "Write-Host $binary",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must fail when a VST3 binary path is missing"));
}

#[test]
fn preflight_requires_nonempty_windows_binary_check() {
    let bad = CI_WORKFLOW.replace("$binaryInfo.Length -le 0", "$false");
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err.to_string().contains("must reject empty VST3 binaries"));
}

#[test]
fn preflight_requires_pre_and_post_artifact_paths() {
    let bad = CI_WORKFLOW.replace(
        "KirinHyphaPOST_artefacts/Release/VST3/Kirin Hypha POST.vst3",
        "KirinHyphaPOST_artefacts/Release/VST3/Kirin Hypha WRONG.vst3",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must verify the layout artifact path"));
}

#[test]
fn preflight_requires_pre_and_post_binary_paths() {
    let bad = CI_WORKFLOW.replace(
        "KirinHyphaPOST_artefacts/Release/VST3/Kirin Hypha POST.vst3/Contents/x86_64-win/Kirin Hypha POST.vst3",
        "KirinHyphaPOST_artefacts/Release/VST3/Kirin Hypha POST.vst3/Contents/x86_64-win/Kirin Hypha WRONG.vst3",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must verify the layout binary path"));
}

#[test]
fn preflight_requires_upload_paths_to_match_layout_paths() {
    let bad = CI_WORKFLOW.replace(
        "            ${{ env.HYPHA_WINDOWS_BUILD_DIR }}/KirinHyphaPOST_artefacts/Release/VST3/Kirin Hypha POST.vst3",
        "            ${{ env.HYPHA_WINDOWS_BUILD_DIR }}/KirinHyphaPOST_artefacts/Release/VST3/Kirin Hypha WRONG.vst3",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must upload the layout artifact path"));
}

#[test]
fn preflight_requires_measured_ci_root_and_live_layout_bindings() {
    for (from, to, reason) in [
        (
            "HYPHA_WINDOWS_BUILD_DIR: D:/kh",
            "HYPHA_WINDOWS_BUILD_DIR: D:/longer/root",
            "must declare the measured short build root",
        ),
        (
            "$env:HYPHA_WINDOWS_BUILD_DIR/KirinHyphaPRE_artefacts",
            "juce_shell/build-windows/KirinHyphaPRE_artefacts",
            "must verify the layout artifact path",
        ),
        (
            "${{ env.HYPHA_WINDOWS_BUILD_DIR }}/KirinHyphaPRE_artefacts",
            "juce_shell/build-windows/KirinHyphaPRE_artefacts",
            "must upload the layout artifact path",
        ),
    ] {
        assert!(CI_WORKFLOW.contains(from), "mutation must reach its input");
        let bad = CI_WORKFLOW.replace(from, to);
        let err = verify_windows_ci_job(&bad).unwrap_err();
        assert!(err.to_string().contains(reason), "{err}");
    }
}

#[test]
fn preflight_requires_windows_artifact_upload_error_on_missing_files() {
    let bad = CI_WORKFLOW.replace("if-no-files-found: error", "if-no-files-found: warn");
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("artifact upload must fail if bundles are missing"));
}

#[test]
fn preflight_requires_windows_release_package_script() {
    let bad = CI_WORKFLOW.replace(
        "node scripts/windows/build-installer.mjs",
        "Write-Host skip-windows-installer",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must run the Windows installer build script"));
}

#[test]
fn preflight_requires_pinned_inno_release_attestation() {
    let bad = CI_WORKFLOW.replace(
        "gh release verify-asset is-6_7_3 'innosetup-6.7.3.exe' --repo jrsoftware/issrc",
        "gh release verify-asset 'innosetup-6.7.3.exe' --repo jrsoftware/issrc",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must verify Inno Setup against its pinned release attestation"));
}

#[test]
fn preflight_requires_quoted_portable_inno_install() {
    let bad = CI_WORKFLOW.replace(
        r#"/PORTABLE=1 /DIR=`"$installDir`" /LOG=`"$installLog`""#,
        "/DIR=$installDir",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must quote the pinned Inno Setup destination"));
}

#[test]
fn preflight_requires_windows_release_package_upload() {
    let bad = CI_WORKFLOW.replace(
        "name: kirin-hypha-windows-installer",
        "name: kirin-hypha-windows-vst3-only",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("primary installer must use a stable artifact name"));
}

#[test]
fn preflight_requires_installer_post_install_verification() {
    let bad = CI_WORKFLOW.replace(
        "scripts/windows/verify-installer.ps1",
        "Write-Host skip-installer-verification",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must run the installer verification script"));
}

#[test]
fn preflight_requires_installer_source_check_and_previous_release_upgrades() {
    for needle in INSTALLER_UPGRADE_STEPS {
        let bad = CI_WORKFLOW.replace(needle, "Write-Host skipped");
        let err = verify_windows_ci_job(&bad).unwrap_err();
        assert!(err.to_string().contains(&format!("must run {needle}")));
    }
}

#[test]
fn preflight_rejects_signing_credentials_in_public_ci() {
    let bad = CI_WORKFLOW.replace(
        "WINDOWS_SIGNING: unsigned",
        "WINDOWS_SIGNING: unsigned\n          ESIGNER_TOTP_SECRET: ${{ secrets.ESIGNER_TOTP_SECRET }}",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must not receive signing credentials"));
}

#[test]
fn preflight_rejects_signed_candidate_or_completed_external_validation() {
    for (from, to) in [
        ("WINDOWS_SIGNING: unsigned", "WINDOWS_SIGNING: signed"),
        (
            "WINDOWS_EXTERNAL_VALIDATION: pending",
            "WINDOWS_EXTERNAL_VALIDATION: complete",
        ),
    ] {
        let bad = CI_WORKFLOW.replace(from, to);
        let err = verify_windows_ci_job(&bad).unwrap_err();
        assert!(err
            .to_string()
            .contains("must remain an unsigned candidate"));
    }
}

#[test]
fn preflight_rejects_mutable_artifact_action_refs() {
    let bad = CI_WORKFLOW
        .lines()
        .map(|line| {
            if line.contains("uses: actions/upload-artifact@") {
                "        uses: actions/upload-artifact@v7"
            } else {
                line
            }
        })
        .collect::<Vec<_>>()
        .join("\n");
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err.to_string().contains("immutable Action SHA"));
}

#[test]
fn preflight_rejects_macos_release_step_in_windows_ci_job() {
    let bad = CI_WORKFLOW.replace(
        "Build JUCE VST3 shell (Windows)",
        "Build JUCE VST3 shell (Windows)\n      - name: notarize",
    );
    let err = verify_windows_ci_job(&bad).unwrap_err();
    assert!(err
        .to_string()
        .contains("must not contain macOS release step"));
}

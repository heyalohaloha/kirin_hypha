#[macro_use]
mod source_fixture;

mod aax_distribution;
mod ci_usage_guard;
mod diagnose_watch;
#[cfg(test)]
mod ffi_unwind_guard;
mod gen_signals;
mod install;
mod macos_codesign;
#[cfg(test)]
mod macos_pluginval_gate;
mod notarize;
#[cfg(test)]
mod os_access;
#[cfg(test)]
mod plugin_display_names;
#[cfg(test)]
mod reference_text;
mod release_gate;
mod release_package;
mod release_package_metadata;
#[cfg(test)]
mod rt_contract_surface;
mod rt_safety;
mod shell_parity;
mod ship_bundle;
mod stamp_version;
mod update_package_binding;
mod windows_preflight;
mod windows_readiness;
mod windows_vst3_layout;

fn main() -> nih_plug_xtask::Result<()> {
    // cargo's workspace config points Kirin OS storage at a test sandbox; xtask works on the real one.
    std::env::remove_var(kirin_measure::TEST_STORAGE_ROOT_ENV);
    let mut args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(|s| s.as_str()) {
        Some("gen-signals") => {
            args.remove(0);
            gen_signals::run(args)
        }
        Some("diagnose-watch") => {
            args.remove(0);
            diagnose_watch::run(args)
        }
        Some("ci-usage-guard") => {
            args.remove(0);
            ci_usage_guard::run(args)
        }
        Some("install") => {
            args.remove(0);
            install::run(args)
        }
        Some("notarize") => {
            args.remove(0);
            notarize::run(args)
        }
        Some("release-package") => {
            args.remove(0);
            release_package::run(args)
        }
        Some("ship-bundle-verify") => {
            args.remove(0);
            ship_bundle::run_verify(args)
        }
        // B-109: nih_plug_xtask が Info.plist 版を 1.0.0 固定で出力するため、bundle 後に egui VST3
        // の版を crate 版へ stamp する（版統一 / G-115-345）。プラグイン挙動・計測は無変更。
        Some("stamp-egui-version") => {
            args.remove(0);
            stamp_version::run(args)
        }
        Some("windows-preflight") => {
            args.remove(0);
            windows_preflight::run(args)
        }
        Some("windows-readiness") => {
            args.remove(0);
            windows_readiness::run(args)
        }
        Some("windows-vst3-layout") => {
            args.remove(0);
            windows_vst3_layout::run(args)
        }
        _ => nih_plug_xtask::main_with_args("cargo xtask", args),
    }
}

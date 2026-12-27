//! The shipped REAPER rows: one per platform, VST3 only.
use super::*;

/// REAPER measures while stopped on a Mac and on Windows as VST3 (real
/// devices, 2026-12-24/25); every other wrapper waits for its own judgement.
#[test]
fn reaper_opens_on_both_platforms_as_vst3_only() {
    let mac = ExactHost {
        os_build: "macOS 25A100",
        process_architecture: "arm64",
        executable: "REAPER",
        version: "7.71",
    };
    for host in [mac, REAPER_WIN] {
        assert!(family_row_open(host, Wrapper::Vst3));
        assert!(admitted(APPROVED_FAMILIES, host, Wrapper::Vst3));
        for wrapper in [Wrapper::Au, Wrapper::Aax] {
            assert!(!family_row_open(host, wrapper));
            assert!(!admitted(APPROVED_FAMILIES, host, wrapper));
        }
    }
}

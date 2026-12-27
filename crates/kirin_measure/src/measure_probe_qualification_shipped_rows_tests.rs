//! One case per shipped row added on 12-27: it starts, and only in its own
//! wrapper, platform, process and one identical PRE/POST host and format.
//! The buffer confirmation and its changes are the C++ book's tests
//! (juce_shell/tests/isolated/ConfirmedDeviceBuffer.cpp).
use super::*;

#[test]
fn each_row_starts_and_only_in_its_own_host_and_format() {
    for (wrapper, mac, executable) in [
        (Wrapper::Vst3, false, "Studio Pro"),
        (Wrapper::Vst3, true, "Studio Pro"),
        (Wrapper::Au, true, "Studio Pro"),
        (Wrapper::Au, true, "Studio One"),
        (Wrapper::Aax, false, "ProTools"),
        (Wrapper::Aax, true, "Pro Tools"),
        (Wrapper::Vst3, true, "Live"),
        (Wrapper::Vst3, true, "BitwigPluginHost-ARM64-NEON"),
    ] {
        let host = ExactHost {
            os_build: if mac {
                "macOS 24G720"
            } else {
                "Windows 10.0.26100"
            },
            process_architecture: if mac { "arm64" } else { "x86_64" },
            executable,
            version: "8.1.2 Build 113407",
        };
        let format = QualifiedProbeFormat { wrapper, ..FORMAT };
        let pre = callback(format, 7);
        let post = callback(format, 11);
        assert!(family_row_open(host, wrapper), "{host:?} {wrapper:?}");
        for automatic in [0, 1] {
            assert!(
                approved_probe_pair_for_mode(automatic, ROUTE, host, pre, host, post).is_some(),
                "{host:?} {wrapper:?}"
            );
        }
        let other_version = ExactHost {
            version: "8.2.0",
            ..host
        };
        assert!(approved_probe_pair(ROUTE, host, pre, other_version, post).is_none());
        // A newer version on both sides is the same family grant (12-14).
        assert!(approved_probe_pair(ROUTE, other_version, pre, other_version, post).is_some());
        let other_buffer = callback(
            QualifiedProbeFormat {
                buffer_frames: 512,
                ..format
            },
            11,
        );
        assert!(approved_probe_pair(ROUTE, host, pre, host, other_buffer).is_none());
        let scanner = ExactHost {
            executable: "Studio Pro Scanner",
            ..host
        };
        assert!(!family_row_open(scanner, wrapper));
    }
}

#[test]
fn another_wrapper_or_platform_does_not_borrow_a_row() {
    let mac = |executable| ExactHost {
        os_build: "macOS 24G720",
        process_architecture: "arm64",
        executable,
        version: "1.0",
    };
    let windows = |executable| ExactHost {
        os_build: "Windows 10.0.26100",
        process_architecture: "x86_64",
        executable,
        version: "1.0",
    };
    for (host, wrapper) in [
        (windows("Studio Pro"), Wrapper::Au),
        (mac("Studio Pro"), Wrapper::Aax),
        (mac("Pro Tools"), Wrapper::Vst3),
        (mac("Pro Tools Developer"), Wrapper::Aax),
        (mac("Live"), Wrapper::Au),
        (windows("Ableton Live 12 Suite"), Wrapper::Vst3),
        (windows("BitwigPluginHost-X64-SSE41"), Wrapper::Vst3),
        (mac("REAPER"), Wrapper::Au),
    ] {
        assert!(!family_row_open(host, wrapper), "{host:?} {wrapper:?}");
    }
}

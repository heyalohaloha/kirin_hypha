use super::*;

// A geometry fixture does not convert an unqualified Windows VST3 family
// into a shipping AUTO/SIGNAL Start path. This does not run a Windows DAW.
#[test]
fn windows_vst3_geometry_matrix_does_not_authorize_auto_results() {
    let families = ["Cubase16.exe", "Studio Pro", "Sonar", "REAPER.exe"];
    for executable in families {
        let host = ExactHost { executable, ..HOST };
        assert!(host_family(executable).is_some());
        for rate_hz in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
            for buffer_frames in [32, 64, 128, 256, 512, 1024, 2048, 4096] {
                let format = QualifiedProbeFormat {
                    rate_hz,
                    buffer_frames,
                    callback_frames: buffer_frames,
                    ..FORMAT
                };
                let pre = callback(format, 2);
                let post = callback(format, 7);
                let geometry_only = [QualifiedRow { host, format }];
                assert!(
                    approved_pair_in_rows(&geometry_only, ROUTE, host, pre, host, post).is_some()
                );
                assert!(
                    approved_probe_pair(ROUTE, host, pre, host, post).is_none(),
                    "synthetic Windows geometry must not grant shipping Start"
                );
                let mixed_callback = callback(
                    QualifiedProbeFormat {
                        callback_frames: 4097,
                        ..format
                    },
                    7,
                );
                assert!(approved_pair_in_rows(
                    &geometry_only,
                    ROUTE,
                    host,
                    pre,
                    host,
                    mixed_callback
                )
                .is_none());
                let changed_device_buffer = callback(
                    QualifiedProbeFormat {
                        buffer_frames: buffer_frames + 1,
                        ..format
                    },
                    7,
                );
                assert!(approved_pair_in_rows(
                    &geometry_only,
                    ROUTE,
                    host,
                    pre,
                    host,
                    changed_device_buffer
                )
                .is_none());
            }
        }
    }
}

#[cfg(feature = "u07q")]
#[test]
fn cubase_mac_vst3_qualification_still_requires_exact_live_pin() {
    for executable in ["Cubase", "Cubase 16", "Cubase16"] {
        let host = ExactHost {
            os_build: "macOS fixture-build",
            process_architecture: "arm64",
            executable,
            ..HOST
        };
        let format = QualifiedProbeFormat {
            buffer_frames: 512,
            callback_frames: 128,
            ..FORMAT
        };
        let a = callback(format, 2);
        let z = callback(format, 7);
        let route = qualification_pair((host, format), ROUTE, (host, a), (host, z)).unwrap();
        assert!(route.admits_pre(ROUTE, a));
        assert!(route.admits_post(ROUTE, z));
        assert!(approved_probe_pair(ROUTE, host, a, host, z).is_none());
        assert!(!route.admits_post(ROUTE, callback(format, 8)));
        let inferred = QualifiedProbeFormat {
            buffer_frames: format.callback_frames,
            ..format
        };
        assert!(qualification_pair((host, inferred), ROUTE, (host, a), (host, z)).is_none());
        let wrong = ExactHost {
            version: "different",
            ..host
        };
        assert!(qualification_pair((host, format), ROUTE, (host, a), (wrong, z)).is_none());
        for other in [
            "Cubase-helper",
            "Cubase 123",
            "Cubase16 history",
            "Cubase.app",
            "Cubase 16.0",
        ] {
            let bad = ExactHost {
                executable: other,
                ..host
            };
            assert!(qualification_pair((bad, format), ROUTE, (bad, a), (bad, z)).is_none());
        }
    }
    let host = ExactHost {
        executable: "Cubase",
        os_build: "Windows fixture-build",
        process_architecture: "x86_64",
        ..HOST
    };
    let a = callback(FORMAT, 2);
    let z = callback(FORMAT, 7);
    assert!(qualification_pair((host, FORMAT), ROUTE, (host, a), (host, z)).is_none());
    let host = ExactHost {
        executable: "Cubase16",
        ..host
    };
    assert!(qualification_pair((host, FORMAT), ROUTE, (host, a), (host, z)).is_some());
}

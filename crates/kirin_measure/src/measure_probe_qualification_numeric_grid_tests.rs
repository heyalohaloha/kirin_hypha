use super::*;

#[test]
fn observed_product_geometry_can_never_exceed_the_cpp_device_bound() {
    let hosts = [
        ("Logic Pro", Wrapper::Au),
        ("REAPER", Wrapper::Vst3),
        ("Cubase", Wrapper::Vst3),
        ("Studio Pro", Wrapper::Vst3),
        ("Sonar", Wrapper::Vst3),
        ("Pro Tools", Wrapper::Aax),
        ("Live", Wrapper::Vst3),
        ("Bitwig Studio", Wrapper::Vst3),
    ];
    for (executable, wrapper) in hosts {
        let host = ExactHost {
            executable,
            os_build: "macOS 24G720",
            process_architecture: "arm64",
            version: "12.4",
        };
        for rate_hz in [7999, 8000, 44100, 48000, 96000, 384000, 384001] {
            for buffer_frames in [0, 1, 256, 528, 4096, 4097, u32::MAX] {
                for callback_frames in [0, 1, 128, 528, 1024, 4096, 4097] {
                    let f = QualifiedProbeFormat {
                        wrapper,
                        rate_hz,
                        buffer_frames,
                        callback_frames,
                        ..FORMAT
                    };
                    let expected = (8000..=384000).contains(&rate_hz)
                        && (1..=4096).contains(&buffer_frames)
                        && (1..=4096).contains(&callback_frames);
                    assert_eq!(f.matches(f), expected, "{executable}: {f:?}");
                    assert_eq!(
                        approved_probe_pair(ROUTE, host, callback(f, 7), host, callback(f, 9))
                            .is_some(),
                        matches!(
                            executable,
                            "Logic Pro" | "REAPER" | "Studio Pro" | "Pro Tools" | "Live"
                        ) && expected,
                        "{executable}: {f:?}"
                    );
                    let a = callback(f, 7);
                    let old = callback(f, 6);
                    assert!(!a.matches(old), "{executable}: cross-generation format");
                }
            }
        }
    }
}

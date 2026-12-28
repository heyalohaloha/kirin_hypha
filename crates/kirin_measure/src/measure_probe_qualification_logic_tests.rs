// Included by measure_probe_qualification_tests.rs: Supported macOS Logic qualification boundary fixtures.
#[test]
fn shipping_logic_au_requires_observed_supported_mac_and_cpu_identity() {
    let au = callback(
        QualifiedProbeFormat {
            wrapper: Wrapper::Au,
            ..FORMAT
        },
        1,
    );
    for (os_build, process_architecture, allowed) in [
        ("macOS 23C64", "x86_64", true),
        ("macOS 24G720", "arm64", true),
        ("macOS 23A344", "x86_64", false),
        ("macOS 23B74", "arm64", false),
        ("macOS 24G", "arm64", false),
        ("macOS 24G720", "arm64ec", false),
        ("Windows 10.0.26100", "x86_64", false),
        ("unknown", "x86_64", false),
    ] {
        let h = ExactHost {
            os_build,
            process_architecture,
            executable: "Logic Pro",
            ..HOST
        };
        assert_eq!(approved_probe_pair(ROUTE, h, au, h, au).is_some(), allowed);
    }
}

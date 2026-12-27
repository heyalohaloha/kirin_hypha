// U07Q host aliases: Studio Pro, Sonar (Cakewalk) and Ableton Live (12-17).
use super::*;

#[test]
fn studio_pro_and_cakewalk_aliases_do_not_grant_aax_admission() {
    let f = callback(
        QualifiedProbeFormat {
            wrapper: Wrapper::Aax,
            ..FORMAT
        },
        7,
    );
    for (name, family) in [
        ("Studio Pro", HostFamily::StudioPro),
        ("Studio One", HostFamily::StudioPro),
        ("Sonar", HostFamily::Cakewalk),
        ("Cakewalk", HostFamily::Cakewalk),
        ("STUDIO PRO.exe", HostFamily::StudioPro),
        ("SONAR.exe", HostFamily::Cakewalk),
    ] {
        assert_eq!(host_family(name), Some(family));
        let host = ExactHost {
            os_build: "Windows 10.0.26100.1234",
            process_architecture: "x86_64",
            executable: name,
            version: "fixture exact version",
        };
        assert!(approved_probe_pair(ROUTE, host, f, host, f).is_none());
    }

    for name in [
        "Studio Product",
        "Studio Pro Scanner",
        "SonarQube",
        "Cakewalk Helper",
    ] {
        assert_eq!(host_family(name), None);
    }
}

#[cfg(feature = "u07q")]
#[test]
fn studio_pro_and_cakewalk_vst3_qualification_retains_an_exact_pin() {
    let windows = "Windows 10.0.26100.1234";
    let mac = "macOS 24G720";
    let f = callback(FORMAT, 7);
    for (os, arch, name) in [
        (windows, "x86_64", "Studio Pro"),
        (windows, "x86_64", "Studio One"),
        (mac, "arm64", "Studio Pro"),
        (mac, "x86_64", "Studio One"),
        (windows, "x86_64", "Sonar"),
        (windows, "x86_64", "Cakewalk"),
        (windows, "x86_64", "Cakewalk Sonar"),
    ] {
        let host = ExactHost {
            os_build: os,
            process_architecture: arch,
            executable: name,
            version: "fixture exact version",
        };
        let other_version = ExactHost {
            version: "different version",
            ..host
        };
        let shipped = approved_probe_pair(ROUTE, host, f, host, f).is_some();
        let qualify = |h, format, pre, post| qualification_pair((h, format), ROUTE, pre, post);
        assert!(qualify(host, FORMAT, (host, f), (host, f)).is_some());
        assert!(qualify(other_version, FORMAT, (host, f), (host, f)).is_none());
        assert!(qualify(host, FORMAT, (host, f), (other_version, f)).is_none());
        assert_eq!(
            approved_probe_pair(ROUTE, host, f, host, f).is_some(),
            shipped
        );
        for wrapper in [Wrapper::Au, Wrapper::Aax] {
            let format = QualifiedProbeFormat { wrapper, ..FORMAT };
            let wrong = callback(format, 7);
            let studio_mac_au =
                os == mac && matches!(name, "Studio Pro" | "Studio One") && wrapper == Wrapper::Au;
            assert_eq!(
                qualify(host, format, (host, wrong), (host, wrong)).is_some(),
                studio_mac_au
            );
        }
    }

    for (os, arch, name) in [
        (mac, "arm64", "Sonar"),
        (mac, "x86_64", "Cakewalk"),
        (windows, "arm64", "Studio Pro"),
        (windows, "x86_64", "SonarQube"),
        (windows, "x86_64", "Cakewalk Sonar Scanner"),
        (mac, "arm64", "Cakewalk Sonar"),
    ] {
        let host = ExactHost {
            os_build: os,
            process_architecture: arch,
            executable: name,
            version: "fixture exact version",
        };
        assert!(qualification_pair((host, FORMAT), ROUTE, (host, f), (host, f)).is_none());
    }
}

#[cfg(feature = "u07q")]
#[test]
fn mac_studio_pro_au_and_live_au_vst3_qualification_never_changes_product_admission() {
    assert_eq!(host_family("Live"), Some(HostFamily::AbletonLive));
    // Classification now also recognizes the Windows executable family.
    // The same unqualified label must still fail the macOS exact pin below.
    assert_eq!(host_family("Ableton Live"), Some(HostFamily::AbletonLive));
    for unknown in ["Live 12 Trial", "Live Scanner", "AUHostingService", "live"] {
        assert_eq!(host_family(unknown), None);
    }

    for (name, wrapper) in [
        ("Studio Pro", Wrapper::Au),
        ("Live", Wrapper::Vst3),
        ("Live", Wrapper::Au),
    ] {
        let host = ExactHost {
            os_build: "macOS fixture build",
            process_architecture: "arm64",
            executable: name,
            version: "fixture full version",
        };
        let format = QualifiedProbeFormat { wrapper, ..FORMAT };
        let f = callback(format, 7);
        let shipped = approved_probe_pair(ROUTE, host, f, host, f).is_some();
        let qualifies = |pinned_host, pre_host, post_host| {
            qualification_pair((pinned_host, format), ROUTE, (pre_host, f), (post_host, f))
                .is_some()
        };
        assert!(qualifies(host, host, host));
        assert!(!qualifies(
            host,
            host,
            ExactHost {
                version: "another build",
                ..host
            }
        ));
        assert!(!qualifies(
            host,
            ExactHost {
                process_architecture: "x86_64",
                ..host
            },
            host
        ));
        assert!(!qualifies(
            host,
            host,
            ExactHost {
                executable: "AUHostingService",
                ..host
            }
        ));
        assert_eq!(
            approved_probe_pair(ROUTE, host, f, host, f).is_some(),
            shipped
        );

        let win = ExactHost {
            os_build: "Windows 10.0.26100.1234",
            process_architecture: "x86_64",
            ..host
        };
        assert!(!qualifies(win, win, win));
    }

    for name in [
        "Ableton Live",
        "Live 12 Trial",
        "AUHostingService",
        "Studio One Scanner",
        "live",
    ] {
        let host = ExactHost {
            os_build: "macOS fixture build",
            process_architecture: "arm64",
            executable: name,
            version: "fixture full version",
        };
        let format = QualifiedProbeFormat {
            wrapper: Wrapper::Au,
            ..FORMAT
        };
        let f = callback(format, 7);
        assert!(qualification_pair((host, format), ROUTE, (host, f), (host, f)).is_none());
    }
}

#[test]
fn released_host_wrappers_match_the_independent_u07_receipts() {
    let cases = [
        ("Logic Pro", Wrapper::Au, true),
        ("REAPER", Wrapper::Vst3, true),
        ("REAPER", Wrapper::Au, false),
        ("Cubase 16", Wrapper::Vst3, false),
        ("Pro Tools", Wrapper::Aax, true),
        ("Studio Pro", Wrapper::Vst3, true),
        ("Studio Pro", Wrapper::Au, true),
        ("Sonar", Wrapper::Vst3, false),
        ("Live", Wrapper::Vst3, true),
        ("Live", Wrapper::Au, false),
    ];
    for (name, wrapper, approved) in cases {
        let host = ExactHost {
            executable: name,
            os_build: "macOS 24G720",
            process_architecture: "x86_64",
            ..HOST
        };
        let f = callback(QualifiedProbeFormat { wrapper, ..FORMAT }, 7);
        assert_eq!(
            approved_probe_pair(ROUTE, host, f, host, f).is_some(),
            approved
        );
        let wrong_version = ExactHost {
            version: "other fixture version",
            ..host
        };
        assert!(approved_probe_pair(ROUTE, host, f, wrong_version, f).is_none());
        let unknown = ExactHost {
            executable: "Unrelated plug-in scanner",
            ..host
        };
        assert!(approved_probe_pair(ROUTE, unknown, f, unknown, f).is_none());
    }
}

#[cfg(feature = "u07q")]
#[test]
fn exact_scope_receipt_cannot_authorize_a_different_os_host_version_arch_or_wrapper() {
    let mac = ExactHost {
        os_build: "macOS 24A23",
        process_architecture: "arm64",
        executable: "REAPER",
        version: "7.71",
    };
    let row = ApprovedFamily {
        family: HostFamily::Reaper,
        wrapper: Wrapper::Au,
        exact_scope: Some(mac),
        platform: None,
        u07_evidence: "only_fixture",
        u07_sha256: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
    };
    assert!(row.matches_platform(mac));
    assert!(!row.matches_platform(ExactHost {
        os_build: "Windows 10.0.19045.4",
        ..mac
    }));
    assert!(!row.matches_platform(ExactHost {
        os_build: "macOS 24A24",
        ..mac
    }));
    assert!(!row.matches_platform(ExactHost {
        executable: "REAPER Scanner",
        ..mac
    }));
    assert!(!row.matches_platform(ExactHost {
        process_architecture: "x86_64",
        ..mac
    }));
    assert!(!row.matches_platform(ExactHost {
        version: "7.72",
        ..mac
    }));
    let format = QualifiedProbeFormat {
        wrapper: Wrapper::Au,
        rate_hz: 48_000,
        buffer_frames: 512,
        callback_frames: 256,
        channels: 2,
        precision: ProbePrecision::Float,
    };
    let route = Route {
        plan: 1,
        prepare_epoch: 2,
        exact_pair: 3,
    };
    let edge = ProbeCallbackFormat {
        format,
        prepare_epoch: NonZeroU64::new(2).unwrap(),
    };
    assert!(approved_probe_pair(route, mac, edge, mac, edge).is_none());
    assert!(qualification_pair((mac, format), route, (mac, edge), (mac, edge)).is_some());
    let scanner = ExactHost {
        executable: "REAPER Scanner",
        ..mac
    };
    assert!(
        qualification_pair((scanner, format), route, (scanner, edge), (scanner, edge)).is_none()
    );
    let v = QualifiedProbeFormat {
        wrapper: Wrapper::Vst3,
        ..format
    };
    assert!(
        approved_pair_when(route, mac, edge, mac, edge, |family, wrapper| row.family
            == family
            && row.wrapper == wrapper
            && row.matches_platform(mac))
        .is_some()
    );
    let edge = ProbeCallbackFormat { format: v, ..edge };
    assert!(
        approved_pair_when(route, mac, edge, mac, edge, |family, wrapper| row.family
            == family
            && row.wrapper == wrapper
            && row.matches_platform(mac))
        .is_none()
    );
}

#[cfg(feature = "u07q")]
#[test]
fn mac_bitwig_private_u07q_only() {
    for executable in ["BitwigPluginHost-x64", "BitwigAudioEngine-arm64"] {
        let host = ExactHost {
            os_build: "macOS fixture build",
            process_architecture: "arm64",
            executable,
            version: "fixture exact version",
        };
        let format = QualifiedProbeFormat {
            wrapper: Wrapper::Vst3,
            ..FORMAT
        };
        let f = callback(format, 7);
        assert!(qualification_pair((host, format), ROUTE, (host, f), (host, f)).is_some());
        assert!(approved_probe_pair(ROUTE, host, f, host, f).is_none());
        let other = ExactHost {
            executable: "BitwigPluginHost-other",
            ..host
        };
        assert!(qualification_pair((host, format), ROUTE, (host, f), (other, f)).is_none());
        for bad in [
            "BitwigPluginHost-",
            "BitwigAudioEngine-foo_bar",
            "BitwigPluginHost-foo scanner",
        ] {
            let other = ExactHost {
                executable: bad,
                ..host
            };
            assert!(qualification_pair((other, format), ROUTE, (other, f), (other, f)).is_none());
        }
        let win = ExactHost {
            os_build: "Windows 10.0.1234",
            process_architecture: "x86_64",
            ..host
        };
        assert!(qualification_pair((win, format), ROUTE, (win, f), (win, f)).is_none());
    }
}

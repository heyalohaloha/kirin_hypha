// U07Q host aliases: Studio Pro, Sonar (Cakewalk) and Ableton Live (12-17).
use super::*;

#[test]
fn studio_pro_and_cakewalk_aliases_do_not_grant_product_admission() {
    let f = callback(FORMAT, 7);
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
        let qualify = |h, format, pre, post| qualification_pair((h, format), ROUTE, pre, post);
        assert!(qualify(host, FORMAT, (host, f), (host, f)).is_some());
        assert!(qualify(other_version, FORMAT, (host, f), (host, f)).is_none());
        assert!(qualify(host, FORMAT, (host, f), (other_version, f)).is_none());
        assert!(approved_probe_pair(ROUTE, host, f, host, f).is_none());
        for wrapper in [Wrapper::Au, Wrapper::Aax] {
            let format = QualifiedProbeFormat { wrapper, ..FORMAT };
            let wrong = callback(format, 7);
            let studio_mac_au = os == mac && name == "Studio Pro" && wrapper == Wrapper::Au;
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
fn mac_studio_pro_au_and_live_au_vst3_are_diagnostic_only() {
    assert_eq!(host_family("Live"), Some(HostFamily::AbletonLive));
    for unknown in [
        "Ableton Live",
        "Live 12 Trial",
        "Live Scanner",
        "AUHostingService",
        "live",
    ] {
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
        assert!(approved_probe_pair(ROUTE, host, f, host, f).is_none());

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
        "Studio One",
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

// Family+wrapper rows scoped by platform (12-14 owner decision "A").
// Fixture rows only: the shipped APPROVED_FAMILIES table is not changed here.
use super::*;

const SHA: &str = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

fn row(family: HostFamily, wrapper: Wrapper, platform: HostPlatform) -> ApprovedFamily {
    ApprovedFamily {
        family,
        wrapper,
        exact_scope: None,
        platform: Some(platform),
        u07_evidence: "fixture_only",
        u07_sha256: SHA,
    }
}

fn admitted(table: &[ApprovedFamily], host: ExactHost<'_>, wrapper: Wrapper) -> bool {
    let f = callback(QualifiedProbeFormat { wrapper, ..FORMAT }, 7);
    approved_pair_in_table(table, ROUTE, host, f, host, f).is_some()
}

const REAPER_WIN: ExactHost<'static> = ExactHost {
    os_build: "Windows 10.0.26100",
    process_architecture: "x86_64",
    executable: "reaper",
    version: "7.27",
};

#[test]
fn platform_row_opens_any_build_version_and_buffer_on_its_platform_only() {
    let table = [row(
        HostFamily::Reaper,
        Wrapper::Vst3,
        HostPlatform::Windows,
    )];
    assert!(admitted(&table, REAPER_WIN, Wrapper::Vst3));
    let newer = ExactHost {
        os_build: "Windows 10.0.19045",
        version: "7.71",
        ..REAPER_WIN
    };
    assert!(admitted(&table, newer, Wrapper::Vst3));
    // A different callback size and DAW buffer is the same family grant.
    let other = QualifiedProbeFormat {
        buffer_frames: 1024,
        callback_frames: 1024,
        rate_hz: 96_000,
        ..FORMAT
    };
    let f = callback(other, 9);
    assert!(approved_pair_in_table(&table, ROUTE, newer, f, newer, f).is_some());
    // Wrapper, platform, CPU and blank/space-padded facts stay closed.
    assert!(!admitted(&table, REAPER_WIN, Wrapper::Au));
    assert!(!admitted(&table, REAPER_WIN, Wrapper::Aax));
    let mac = ExactHost {
        os_build: "macOS 24G720",
        executable: "REAPER",
        process_architecture: "arm64",
        ..REAPER_WIN
    };
    assert!(!admitted(&table, mac, Wrapper::Vst3));
    for bad in [
        ExactHost {
            process_architecture: "arm64",
            ..REAPER_WIN
        },
        ExactHost {
            process_architecture: "arm64ec",
            ..REAPER_WIN
        },
        ExactHost {
            os_build: "Windows ",
            ..REAPER_WIN
        },
        ExactHost {
            os_build: "Windows  10",
            ..REAPER_WIN
        },
        ExactHost {
            version: "",
            ..REAPER_WIN
        },
        ExactHost {
            version: " 7.27",
            ..REAPER_WIN
        },
        ExactHost {
            executable: "reaper_host64",
            ..REAPER_WIN
        },
        ExactHost {
            executable: "REAPER Scanner",
            ..REAPER_WIN
        },
    ] {
        assert!(!admitted(&table, bad, Wrapper::Vst3), "{bad:?}");
    }
}

#[test]
fn platform_row_still_needs_one_exact_host_format_route_and_evidence() {
    let table = [row(
        HostFamily::Reaper,
        Wrapper::Vst3,
        HostPlatform::Windows,
    )];
    let f = callback(FORMAT, 7);
    let other_version = ExactHost {
        version: "7.28",
        ..REAPER_WIN
    };
    assert!(approved_pair_in_table(&table, ROUTE, REAPER_WIN, f, other_version, f).is_none());
    let g = callback(
        QualifiedProbeFormat {
            buffer_frames: 512,
            ..FORMAT
        },
        7,
    );
    assert!(approved_pair_in_table(&table, ROUTE, REAPER_WIN, f, REAPER_WIN, g).is_none());
    let broken = Route { plan: 0, ..ROUTE };
    assert!(approved_pair_in_table(&table, broken, REAPER_WIN, f, REAPER_WIN, f).is_none());
    let unsigned = [ApprovedFamily {
        u07_sha256: "short",
        ..row(HostFamily::Reaper, Wrapper::Vst3, HostPlatform::Windows)
    }];
    assert!(!admitted(&unsigned, REAPER_WIN, Wrapper::Vst3));
    // An exact pin and a platform scope together are a malformed row.
    let both = [ApprovedFamily {
        exact_scope: Some(REAPER_WIN),
        ..row(HostFamily::Reaper, Wrapper::Vst3, HostPlatform::Windows)
    }];
    assert!(!admitted(&both, REAPER_WIN, Wrapper::Vst3));
    // The shipped table has its own judged REAPER Windows row.
    assert!(approved_probe_pair(ROUTE, REAPER_WIN, f, REAPER_WIN, f).is_some());
}

#[test]
fn each_platform_row_names_only_the_daws_own_audio_process() {
    use HostFamily as F;
    use HostPlatform::{MacOs as M, Windows as W};
    let cases: &[(F, Wrapper, HostPlatform, &str, &str, bool)] = &[
        (F::Reaper, Wrapper::Vst3, M, "REAPER", "arm64", true),
        (F::Cubase, Wrapper::Vst3, W, "Cubase14", "x86_64", true),
        (F::Cubase, Wrapper::Vst3, M, "Cubase 14", "arm64", true),
        (F::Cubase, Wrapper::Vst3, M, "Cubase", "x86_64", true),
        (
            F::Cubase,
            Wrapper::Vst3,
            W,
            "CubaseScanner",
            "x86_64",
            false,
        ),
        (F::Cubase, Wrapper::Vst3, W, "Cubase 014", "x86_64", false),
        (F::StudioPro, Wrapper::Vst3, W, "Studio Pro", "x86_64", true),
        (F::StudioPro, Wrapper::Vst3, M, "Studio One", "arm64", true),
        (F::Cakewalk, Wrapper::Vst3, W, "Sonar", "x86_64", true),
        (F::Cakewalk, Wrapper::Vst3, W, "Cakewalk", "x86_64", true),
        (F::Cakewalk, Wrapper::Vst3, M, "Sonar", "arm64", false),
        (F::ProTools, Wrapper::Aax, M, "Pro Tools", "x86_64", true),
        (F::ProTools, Wrapper::Aax, W, "ProTools", "x86_64", true),
        (
            F::ProTools,
            Wrapper::Aax,
            M,
            "Pro Tools Developer",
            "arm64",
            false,
        ),
        (F::ProTools, Wrapper::Aax, W, "Pro Tools", "x86_64", false),
        (F::AbletonLive, Wrapper::Vst3, M, "Live", "arm64", true),
        (
            F::AbletonLive,
            Wrapper::Vst3,
            W,
            "Ableton Live 12 Suite",
            "x86_64",
            true,
        ),
        (
            F::AbletonLive,
            Wrapper::Vst3,
            W,
            "Ableton Live 12 Suite 2",
            "x86_64",
            false,
        ),
        (F::AbletonLive, Wrapper::Vst3, W, "Live", "x86_64", false),
        (
            F::Bitwig,
            Wrapper::Vst3,
            M,
            "BitwigPluginHost-ARM64-NEON",
            "arm64",
            true,
        ),
        (
            F::Bitwig,
            Wrapper::Vst3,
            W,
            "BitwigAudioEngine-X64-AVX2",
            "x86_64",
            true,
        ),
        (F::Bitwig, Wrapper::Vst3, M, "Bitwig Studio", "arm64", false),
        (
            F::Bitwig,
            Wrapper::Vst3,
            W,
            "BitwigPluginHost-",
            "x86_64",
            false,
        ),
    ];
    for &(family, wrapper, platform, executable, arch, expected) in cases {
        let host = ExactHost {
            os_build: if platform == M {
                "macOS 24G720"
            } else {
                "Windows 10.0.26100"
            },
            process_architecture: arch,
            executable,
            version: "1.0",
        };
        let table = [row(family, wrapper, platform)];
        assert_eq!(
            admitted(&table, host, wrapper),
            expected,
            "{executable} {platform:?}"
        );
        // No family-wide row ever crosses to another family.
        let reaper = [row(F::Reaper, wrapper, platform)];
        if family != F::Reaper {
            assert!(!admitted(&reaper, host, wrapper), "{executable}");
        }
    }
}

#[test]
fn new_classifications_never_reach_the_shipped_table() {
    assert_eq!(
        host_family("BitwigPluginHost-X64-SSE41"),
        Some(HostFamily::Bitwig)
    );
    assert_eq!(
        host_family("BitwigAudioEngine-ARM64-NEON"),
        Some(HostFamily::Bitwig)
    );
    assert_eq!(host_family("Bitwig Studio"), None);
    assert_eq!(
        host_family("Ableton Live 12 Suite"),
        Some(HostFamily::AbletonLive)
    );
    for (executable, os, arch) in [
        ("BitwigPluginHost-X64-SSE41", "Windows 10.0.26100", "x86_64"),
        ("Ableton Live 12 Suite", "Windows 10.0.26100", "x86_64"),
        ("Bitwig Studio", "macOS 24G720", "arm64"),
        ("Cubase 14", "macOS 24G720", "arm64"),
    ] {
        let host = ExactHost {
            os_build: os,
            process_architecture: arch,
            executable,
            version: "1.0",
        };
        assert!(
            !admitted(APPROVED_FAMILIES, host, Wrapper::Vst3),
            "{executable}"
        );
    }
}

#[test]
fn the_buffer_offer_opens_only_with_a_row_for_that_host_and_wrapper() {
    let cubase = ExactHost {
        executable: "Cubase14",
        version: "14.0.30",
        ..REAPER_WIN
    };
    // The family-wide Cubase Windows VST3 also covers this older valid stem.
    assert!(family_row_open(cubase, Wrapper::Vst3));
    assert!(!family_row_open(REAPER_WIN, Wrapper::Aax));
    let table = [row(
        HostFamily::Cubase,
        Wrapper::Vst3,
        HostPlatform::Windows,
    )];
    assert!(family_row_open_in(&table, cubase, Wrapper::Vst3));
    assert!(!family_row_open_in(&table, cubase, Wrapper::Aax));
    assert!(!family_row_open_in(&table, REAPER_WIN, Wrapper::Vst3));
    let scanner = ExactHost {
        executable: "CubaseScanner",
        ..cubase
    };
    assert!(!family_row_open_in(&table, scanner, Wrapper::Vst3));
    let mac = ExactHost {
        os_build: "macOS 24G720",
        executable: "Cubase 14",
        ..cubase
    };
    assert!(!family_row_open_in(&table, mac, Wrapper::Vst3));
}

#[test]
fn n1502_scoped_rows_open_only_matching_format_and_do_not_relax_pair_identity() {
    let aliases = [
        ("Cubase 16", "16.0.5.174", HostFamily::Cubase, 48_000, 480),
        ("Cubase16", "16.0.5.174", HostFamily::Cubase, 48_000, 480),
        ("Sonar", "32.10.0.021", HostFamily::Cakewalk, 44_100, 441),
        ("Cakewalk", "32.10.0.021", HostFamily::Cakewalk, 44_100, 441),
        (
            "Cakewalk Sonar",
            "32.10.0.021",
            HostFamily::Cakewalk,
            44_100,
            441,
        ),
    ];
    for (executable, version, family, rate_hz, buffer_frames) in aliases {
        let windows = ExactHost {
            os_build: "Windows 10.0.26300.10251",
            process_architecture: "x86_64",
            executable,
            version,
        };
        assert_eq!(host_family(executable), Some(family));
        let mac = ExactHost {
            os_build: "macOS 25A100",
            process_architecture: "arm64",
            ..windows
        };
        for wrapper in [Wrapper::Au, Wrapper::Vst3, Wrapper::Aax] {
            let f = callback(
                QualifiedProbeFormat {
                    wrapper,
                    rate_hz,
                    buffer_frames,
                    callback_frames: buffer_frames,
                    ..FORMAT
                },
                7,
            );
            assert_eq!(family_row_open(windows, wrapper), wrapper == Wrapper::Vst3);
            assert_eq!(
                approved_probe_pair(ROUTE, windows, f, windows, f).is_some(),
                wrapper == Wrapper::Vst3
            );
            assert!(!family_row_open(mac, wrapper));
            assert!(approved_probe_pair(ROUTE, mac, f, mac, f).is_none());
            let version_changed = ExactHost {
                version: "0.0",
                ..windows
            };
            assert!(approved_probe_pair(ROUTE, windows, f, version_changed, f).is_none());
            let changed = callback(
                QualifiedProbeFormat {
                    callback_frames: buffer_frames + 1,
                    ..f.format
                },
                7,
            );
            assert!(approved_probe_pair(ROUTE, windows, f, windows, changed).is_none());
        }
    }
}

#[test]
fn n1502_keeps_unlisted_hosts_and_wrappers_closed_and_preserves_logic_au() {
    for executable in [
        "REAPER Scanner",
        "Studio Pro Scanner",
        "ProToolsScanner",
        "CubaseScanner",
        "Cubase 16.exe",
        "Sonar.exe",
    ] {
        let host = ExactHost {
            executable,
            ..REAPER_WIN
        };
        for wrapper in [Wrapper::Au, Wrapper::Vst3, Wrapper::Aax] {
            assert!(!family_row_open(host, wrapper));
            assert!(!admitted(APPROVED_FAMILIES, host, wrapper));
        }
    }
    let mac = ExactHost {
        os_build: "macOS 25A100",
        process_architecture: "arm64",
        executable: "Logic Pro",
        version: "12.4",
    };
    assert!(family_row_open(mac, Wrapper::Au));
    assert!(admitted(APPROVED_FAMILIES, mac, Wrapper::Au));
    assert!(!family_row_open(mac, Wrapper::Vst3));
    assert!(!family_row_open(mac, Wrapper::Aax));
    // The whole shipped table by name: a row nobody judged cannot hide in a count.
    use HostFamily as F;
    use HostPlatform::{MacOs as M, Windows as W};
    let shipped: Vec<_> = APPROVED_FAMILIES
        .iter()
        .map(|r| (r.family, r.wrapper, r.platform, r.exact_scope.is_none()))
        .collect();
    let expected = [
        (F::LogicPro, Wrapper::Au, None),
        (F::Cubase, Wrapper::Vst3, Some(W)),
        (F::Cakewalk, Wrapper::Vst3, Some(W)),
        (F::Reaper, Wrapper::Vst3, Some(M)),
        (F::Reaper, Wrapper::Vst3, Some(W)),
        (F::StudioPro, Wrapper::Vst3, Some(W)),
        (F::ProTools, Wrapper::Aax, Some(W)),
        (F::AbletonLive, Wrapper::Vst3, Some(M)),
        (F::Bitwig, Wrapper::Vst3, Some(M)),
        (F::StudioPro, Wrapper::Vst3, Some(M)),
        (F::StudioPro, Wrapper::Au, Some(M)),
        (F::ProTools, Wrapper::Aax, Some(M)),
    ];
    assert_eq!(shipped, expected.map(|(f, w, p)| (f, w, p, true)));
    assert!(APPROVED_FAMILIES.iter().all(|r| r.has_evidence_reference()));
}

#[test]
fn n1502_judged_rows_open_signal_and_auto_and_reject_unknown_modes() {
    let logic = ExactHost {
        os_build: "macOS 25A100",
        process_architecture: "arm64",
        executable: "Logic Pro",
        version: "12.4",
    };
    let mac_au = callback(
        QualifiedProbeFormat {
            wrapper: Wrapper::Au,
            ..FORMAT
        },
        7,
    );
    for mode in [0, 1] {
        assert!(approved_probe_pair_for_mode(mode, ROUTE, logic, mac_au, logic, mac_au).is_some());
    }
    assert!(approved_probe_pair_for_mode(255, ROUTE, logic, mac_au, logic, mac_au).is_none());
    let vst3 = callback(FORMAT, 7);
    for (executable, version) in [("Cubase 16", "16.0.5.174"), ("Sonar", "32.10.0.021")] {
        let hos = ExactHost {
            executable,
            version,
            ..REAPER_WIN
        };
        for mode in [0, 1] {
            assert!(approved_probe_pair_for_mode(mode, ROUTE, hos, vst3, hos, vst3).is_some());
        }
        assert!(approved_probe_pair_for_mode(2, ROUTE, hos, vst3, hos, vst3).is_none());
        let changed = ExactHost {
            version: "0.0",
            ..hos
        };
        for mode in [0, 1] {
            assert!(approved_probe_pair_for_mode(mode, ROUTE, hos, vst3, changed, vst3).is_none());
        }
    }
    // A DAW without a judged row opens neither.
    let other = ExactHost {
        executable: "ProTools",
        ..REAPER_WIN
    };
    for mode in [0, 1] {
        assert!(approved_probe_pair_for_mode(mode, ROUTE, other, vst3, other, vst3).is_none());
    }
}

#[path = "measure_probe_qualification_shipped_rows_tests.rs"]
mod shipped_rows;

#[path = "measure_probe_qualification_unjudged_tests.rs"]
mod unjudged_hosts;

#[path = "measure_probe_qualification_reaper_tests.rs"]
mod reaper_rows;

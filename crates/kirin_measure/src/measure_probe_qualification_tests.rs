use super::*;

const HOST: ExactHost<'static> = ExactHost {
    os_build: "fixture-os-build",
    process_architecture: "fixture-arch",
    executable: "fixture-host",
    version: "fixture-version",
};
const FORMAT: QualifiedProbeFormat = QualifiedProbeFormat {
    wrapper: Wrapper::Vst3,
    rate_hz: 48_000,
    buffer_frames: 256,
    callback_frames: 256,
    channels: 2,
    precision: ProbePrecision::Float,
};
const ROUTE: Route = Route {
    plan: 1,
    prepare_epoch: 2,
    exact_pair: 3,
};

fn callback(format: QualifiedProbeFormat, epoch: u64) -> ProbeCallbackFormat {
    ProbeCallbackFormat {
        format,
        prepare_epoch: NonZeroU64::new(epoch).unwrap(),
    }
}

#[test]
fn fixture_row_requires_exact_host_and_format_on_both_sides() {
    let rows = [QualifiedRow {
        host: HOST,
        format: FORMAT,
    }];
    let good = callback(FORMAT, 2);
    let admit = |pre_host, pre, post_host, post| {
        approved_pair_in_rows(&rows, ROUTE, pre_host, pre, post_host, post).is_some()
    };
    assert!(admit(HOST, good, HOST, good));
    for host in [
        ExactHost {
            os_build: "other",
            ..HOST
        },
        ExactHost {
            process_architecture: "other",
            ..HOST
        },
        ExactHost {
            executable: "other",
            ..HOST
        },
        ExactHost {
            version: "other",
            ..HOST
        },
        ExactHost {
            version: "",
            ..HOST
        },
    ] {
        assert!(!admit(host, good, HOST, good));
        assert!(!admit(HOST, good, host, good));
    }
    for format in [
        QualifiedProbeFormat {
            wrapper: Wrapper::Au,
            ..FORMAT
        },
        QualifiedProbeFormat {
            rate_hz: 44_100,
            ..FORMAT
        },
        QualifiedProbeFormat {
            buffer_frames: 512,
            ..FORMAT
        },
        QualifiedProbeFormat {
            callback_frames: 512,
            ..FORMAT
        },
        QualifiedProbeFormat {
            channels: 1,
            ..FORMAT
        },
        QualifiedProbeFormat {
            precision: ProbePrecision::Double,
            ..FORMAT
        },
    ] {
        let changed = callback(format, 2);
        assert!(!admit(HOST, changed, HOST, good));
        assert!(!admit(HOST, good, HOST, changed));
    }
}

#[test]
fn fixture_admission_expires_on_reprepare_or_pair_change() {
    let rows = [QualifiedRow {
        host: HOST,
        format: FORMAT,
    }];
    let original = callback(FORMAT, 2);
    let admission = approved_pair_in_rows(&rows, ROUTE, HOST, original, HOST, original).unwrap();
    assert!(admission.admits_pre(ROUTE, original));
    assert!(admission.admits_post(ROUTE, original));
    let reprepare = callback(FORMAT, 3);
    assert!(!admission.admits_pre(ROUTE, reprepare));
    assert!(!admission.admits_post(ROUTE, reprepare));
    let changed_pair = Route {
        exact_pair: 4,
        ..ROUTE
    };
    assert!(!admission.admits_pre(changed_pair, original));
    assert!(!admission.admits_post(changed_pair, original));
}

#[test]
fn shipped_table_does_not_admit_a_fixture() {
    let format = callback(FORMAT, 2);
    assert!(approved_probe_pair(ROUTE, HOST, format, HOST, format).is_none());
}

// Test constants are not entries in the shipped approval table.
const LOGIC: ExactHost<'static> = ExactHost {
    executable: "Logic Pro",
    ..HOST
};
const AU: QualifiedProbeFormat = QualifiedProbeFormat {
    wrapper: Wrapper::Au,
    ..FORMAT
};
const ONLY_LOGIC_AU: &[(HostFamily, Wrapper)] = &[(HostFamily::LogicPro, Wrapper::Au)];

#[test]
fn family_grant_survives_a_new_matched_build_and_format() {
    for (host, format) in [
        (LOGIC, AU),
        (
            ExactHost {
                executable: "Logic Pro X",
                version: "other-version",
                os_build: "other-build",
                process_architecture: "other-arch",
            },
            QualifiedProbeFormat {
                rate_hz: 96_000,
                buffer_frames: 512,
                callback_frames: 128,
                channels: 1,
                precision: ProbePrecision::Double,
                ..AU
            },
        ),
    ] {
        let pre = callback(format, 2);
        let post = callback(format, 7);
        let admission =
            approved_pair_in_families(ONLY_LOGIC_AU, ROUTE, host, pre, host, post).unwrap();
        assert!(admission.admits_pre(ROUTE, pre));
        assert!(admission.admits_post(ROUTE, post));
        assert!(!admission.admits_pre(ROUTE, callback(format, 3)));
        assert!(!admission.admits_post(ROUTE, callback(format, 8)));
        let changed = Route {
            exact_pair: 4,
            ..ROUTE
        };
        assert!(!admission.admits_pre(changed, pre));
        assert!(!admission.admits_post(changed, post));
        let other = QualifiedProbeFormat {
            buffer_frames: 64,
            ..format
        };
        assert!(!admission.admits_pre(ROUTE, callback(other, 2)));
        assert!(!admission.admits_post(ROUTE, callback(other, 7)));
        assert!(!admission.same_tail_format(ROUTE, callback(other, 7)));
    }
}

#[test]
fn family_grant_never_normalizes_mismatched_or_blank_hosts() {
    let ok = callback(AU, 2);
    let admit = |a, b| approved_pair_in_families(ONLY_LOGIC_AU, ROUTE, a, ok, b, ok).is_some();
    for other in [
        ExactHost {
            os_build: "different",
            ..LOGIC
        },
        ExactHost {
            process_architecture: "aarch64",
            ..LOGIC
        },
        ExactHost {
            executable: "logic-pro",
            ..LOGIC
        },
        ExactHost {
            version: "other",
            ..LOGIC
        },
    ] {
        assert!(admit(other, other));
        assert!(!admit(other, LOGIC));
        assert!(!admit(LOGIC, other));
    }
    for blank in [
        ExactHost {
            os_build: " ",
            ..LOGIC
        },
        ExactHost {
            process_architecture: "",
            ..LOGIC
        },
        ExactHost {
            executable: "  ",
            ..LOGIC
        },
        ExactHost {
            version: "",
            ..LOGIC
        },
    ] {
        assert!(!admit(blank, blank));
    }
}

#[test]
fn family_grant_retains_both_formats_ranges_and_valid_route() {
    let admit = |route, a, b| {
        approved_pair_in_families(
            ONLY_LOGIC_AU,
            route,
            LOGIC,
            callback(a, 2),
            LOGIC,
            callback(b, 3),
        )
        .is_some()
    };
    for bad in [
        Route { plan: 0, ..ROUTE },
        Route {
            exact_pair: 0,
            ..ROUTE
        },
        Route {
            prepare_epoch: 0,
            ..ROUTE
        },
    ] {
        assert!(!admit(bad, AU, AU));
    }
    for bad in [
        FORMAT,
        QualifiedProbeFormat {
            rate_hz: 7999,
            ..AU
        },
        QualifiedProbeFormat {
            rate_hz: 384_001,
            ..AU
        },
        QualifiedProbeFormat {
            buffer_frames: 0,
            ..AU
        },
        QualifiedProbeFormat {
            callback_frames: 0,
            ..AU
        },
        QualifiedProbeFormat {
            callback_frames: 4097,
            ..AU
        },
        QualifiedProbeFormat { channels: 0, ..AU },
        QualifiedProbeFormat { channels: 3, ..AU },
    ] {
        assert!(!admit(ROUTE, bad, bad));
        assert!(!admit(ROUTE, bad, AU));
        assert!(!admit(ROUTE, AU, bad));
    }
    for other in [
        QualifiedProbeFormat {
            rate_hz: 8000,
            ..AU
        },
        QualifiedProbeFormat {
            rate_hz: 384_000,
            ..AU
        },
        QualifiedProbeFormat {
            buffer_frames: 1,
            ..AU
        },
        QualifiedProbeFormat {
            callback_frames: 1,
            ..AU
        },
        QualifiedProbeFormat {
            callback_frames: 4096,
            ..AU
        },
        QualifiedProbeFormat { channels: 1, ..AU },
        QualifiedProbeFormat {
            precision: ProbePrecision::Double,
            ..AU
        },
    ] {
        assert!(admit(ROUTE, other, other));
        assert!(!admit(ROUTE, other, AU));
        assert!(!admit(ROUTE, AU, other));
    }
}

#[test]
fn family_and_wrapper_are_a_pair_and_not_two_independent_lists() {
    let rows = [
        (HostFamily::LogicPro, Wrapper::Au),
        (HostFamily::Reaper, Wrapper::Vst3),
        (HostFamily::Cubase, Wrapper::Vst3),
        (HostFamily::ProTools, Wrapper::Aax),
    ];
    for (name, wrapper) in [
        ("Logic Pro", Wrapper::Au),
        ("LOGIC.Pro X", Wrapper::Au),
        ("reaper", Wrapper::Vst3),
        ("REAPER.exe", Wrapper::Vst3),
        ("Cubase 16", Wrapper::Vst3),
        ("Cubase Artist 15", Wrapper::Vst3),
        ("Cubase Elements", Wrapper::Vst3),
        ("Pro Tools Developer", Wrapper::Aax),
        ("ProTools Ultimate", Wrapper::Aax),
        ("Pro Tools", Wrapper::Aax),
    ] {
        let host = ExactHost {
            executable: name,
            ..HOST
        };
        for w in [Wrapper::Au, Wrapper::Vst3, Wrapper::Aax] {
            let f = callback(
                QualifiedProbeFormat {
                    wrapper: w,
                    ..FORMAT
                },
                5,
            );
            assert_eq!(
                approved_pair_in_families(&rows, ROUTE, host, f, host, f).is_some(),
                w == wrapper,
            );
            assert!(approved_pair_in_families(&[], ROUTE, host, f, host, f).is_none());
            if APPROVED_FAMILIES.is_empty() {
                assert!(approved_probe_pair(ROUTE, host, f, host, f).is_none());
            }
        }
    }
    let f = callback(FORMAT, 9);
    for name in ["Studio One", "Not REAPER", "Logic", "----"] {
        let host = ExactHost {
            executable: name,
            ..HOST
        };
        assert!(approved_pair_in_families(&rows, ROUTE, host, f, host, f).is_none());
    }
    let reaper = ExactHost {
        executable: "REAPER",
        ..HOST
    };
    assert!(approved_pair_in_families(ONLY_LOGIC_AU, ROUTE, reaper, f, reaper, f).is_none());
}

#[cfg(feature = "u07q")]
#[test]
fn qualification_requires_a_pin_and_never_changes_shipped_admission() {
    let host = ExactHost {
        os_build: "macOS 23A1",
        executable: "REAPER",
        version: "7.1 / build 123",
        process_architecture: "x86_64",
    };
    let pin = (host, FORMAT);
    let pre = (host, callback(FORMAT, 3));
    let post = (host, callback(FORMAT, 4));
    // The shipped answer is whatever the approval table says today (REAPER
    // VST3 may be approved later); qualifying must not change it.
    let shipped = approved_probe_pair(ROUTE, host, pre.1, host, post.1).is_some();
    let admission = qualification_pair(pin, ROUTE, pre, post).unwrap();
    assert!(!admission.admits_pre(ROUTE, post.1));
    assert_eq!(
        approved_probe_pair(ROUTE, host, pre.1, host, post.1).is_some(),
        shipped
    );
    let wrong = ExactHost {
        version: "7.1",
        ..host
    };
    assert!(qualification_pair((wrong, FORMAT), ROUTE, pre, post).is_none());
    let changed = QualifiedProbeFormat {
        buffer_frames: 128,
        ..FORMAT
    };
    assert!(qualification_pair((host, changed), ROUTE, pre, post).is_none());
    for bad in [
        ExactHost {
            executable: "Logic Pro",
            ..host
        },
        ExactHost {
            os_build: "macOS ",
            ..host
        },
        ExactHost {
            executable: "Cubase 16",
            ..host
        },
    ] {
        assert!(qualification_pair((bad, FORMAT), ROUTE, (bad, pre.1), (bad, post.1)).is_none());
    }
}

#[path = "measure_probe_qualification_tests_hosts.rs"]
mod hosts;

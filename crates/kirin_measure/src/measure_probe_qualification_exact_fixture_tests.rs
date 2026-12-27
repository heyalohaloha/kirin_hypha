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

#[cfg(feature = "u07q")]
#[test]
fn studio_one_au_older_name_can_enter_qualification_only_on_exact_macos_pair() {
    let au = QualifiedProbeFormat {
        wrapper: Wrapper::Au,
        buffer_frames: 512,
        callback_frames: 128,
        ..FORMAT
    };
    let mac = ExactHost {
        os_build: "macOS fixture-build",
        process_architecture: "arm64",
        executable: "Studio One",
        ..HOST
    };
    let left = callback(au, 2);
    let right = callback(au, 7);
    let actual = qualification_pair((mac, au), ROUTE, (mac, left), (mac, right)).unwrap();
    assert!(actual.admits_pre(ROUTE, left));
    assert!(actual.admits_post(ROUTE, right));
    assert!(!actual.admits_post(ROUTE, callback(au, 8)));
    assert!(approved_probe_pair(ROUTE, mac, left, mac, right).is_none());
    for other in [
        ExactHost {
            executable: "Studio Pro",
            ..mac
        },
        ExactHost {
            executable: "Studio One Helper",
            ..mac
        },
        ExactHost {
            os_build: "Windows fixture-build",
            ..mac
        },
        ExactHost {
            version: "other",
            ..mac
        },
    ] {
        assert!(qualification_pair((mac, au), ROUTE, (mac, left), (other, right)).is_none());
    }
    let win = ExactHost {
        os_build: "Windows fixture-build",
        process_architecture: "x86_64",
        ..mac
    };
    assert!(qualification_pair((win, au), ROUTE, (win, left), (win, right)).is_none());
}

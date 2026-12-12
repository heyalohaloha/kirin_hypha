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
const ROUTE: Route = Route { plan: 1, prepare_epoch: 2, exact_pair: 3 };

fn callback(format: QualifiedProbeFormat, epoch: u64) -> ProbeCallbackFormat {
    ProbeCallbackFormat { format, prepare_epoch: NonZeroU64::new(epoch).unwrap() }
}

#[test]
fn fixture_row_requires_exact_host_and_format_on_both_sides() {
    let rows = [QualifiedRow { host: HOST, format: FORMAT }];
    let good = callback(FORMAT, 2);
    let admit = |pre_host, pre, post_host, post| {
        approved_pair_in_rows(&rows, ROUTE, pre_host, pre, post_host, post).is_some()
    };
    assert!(admit(HOST, good, HOST, good));
    for host in [
        ExactHost { os_build: "other", ..HOST },
        ExactHost { process_architecture: "other", ..HOST },
        ExactHost { executable: "other", ..HOST },
        ExactHost { version: "other", ..HOST },
        ExactHost { version: "", ..HOST },
    ] {
        assert!(!admit(host, good, HOST, good));
        assert!(!admit(HOST, good, host, good));
    }
    for format in [
        QualifiedProbeFormat { wrapper: Wrapper::Au, ..FORMAT },
        QualifiedProbeFormat { rate_hz: 44_100, ..FORMAT },
        QualifiedProbeFormat { buffer_frames: 512, ..FORMAT },
        QualifiedProbeFormat { callback_frames: 512, ..FORMAT },
        QualifiedProbeFormat { channels: 1, ..FORMAT },
        QualifiedProbeFormat { precision: ProbePrecision::Double, ..FORMAT },
    ] {
        let changed = callback(format, 2);
        assert!(!admit(HOST, changed, HOST, good));
        assert!(!admit(HOST, good, HOST, changed));
    }
}

#[test]
fn fixture_admission_expires_on_reprepare_or_pair_change() {
    let rows = [QualifiedRow { host: HOST, format: FORMAT }];
    let original = callback(FORMAT, 2);
    let admission = approved_pair_in_rows(&rows, ROUTE, HOST, original, HOST, original).unwrap();
    assert!(admission.admits_pre(ROUTE, original));
    assert!(admission.admits_post(ROUTE, original));
    let reprepare = callback(FORMAT, 3);
    assert!(!admission.admits_pre(ROUTE, reprepare));
    assert!(!admission.admits_post(ROUTE, reprepare));
    let changed_pair = Route { exact_pair: 4, ..ROUTE };
    assert!(!admission.admits_pre(changed_pair, original));
    assert!(!admission.admits_post(changed_pair, original));
}

#[test]
fn shipped_table_does_not_admit_a_fixture() {
    let format = callback(FORMAT, 2);
    assert!(approved_probe_pair(ROUTE, HOST, format, HOST, format).is_none());
}

//! Hosts without a judged row stay closed, whatever their own fixtures prove.
use super::*;

#[test]
fn n1614_six_synthetic_pairs_stay_test_only_even_when_both_loaded_roles_match() {
    use HostFamily as F;
    use HostPlatform::{MacOs as M, Windows as W};
    for (family, wrapper, platform, executable) in [
        (F::Reaper, Wrapper::Au, M, "REAPER"),
        (F::Cubase, Wrapper::Vst3, M, "Cubase 14"),
        (F::AbletonLive, Wrapper::Vst3, W, "Ableton Live 12 Suite"),
        (F::Bitwig, Wrapper::Vst3, W, "BitwigPluginHost-X64-SSE41"),
        (F::LogicPro, Wrapper::Vst3, M, "Logic Pro"),
        (F::ProTools, Wrapper::Vst3, W, "ProTools"),
    ] {
        let host = ExactHost {
            os_build: if platform == M {
                "macOS 24G720"
            } else {
                "Windows 10.0.26100"
            },
            process_architecture: if platform == M { "arm64" } else { "x86_64" },
            executable,
            version: "1.0",
        };
        let exact = QualifiedProbeFormat { wrapper, ..FORMAT };
        let pre = callback(exact, 7);
        let post = callback(exact, 11);
        let local_table = [row(family, wrapper, platform)];
        assert!(
            approved_pair_in_table(&local_table, ROUTE, host, pre, host, post).is_some(),
            "{host:?}"
        );
        assert!(
            !family_row_open(host, wrapper),
            "production has not judged {host:?}"
        );
        for automatic in [0, 1] {
            assert!(
                approved_probe_pair_for_mode(automatic, ROUTE, host, pre, host, post).is_none()
            );
        }
        let wrong_host = ExactHost {
            version: "1.1",
            ..host
        };
        let wrong_format = callback(
            QualifiedProbeFormat {
                rate_hz: 96_000,
                ..exact
            },
            11,
        );
        assert!(approved_pair_in_table(&local_table, ROUTE, host, pre, wrong_host, post).is_none());
        assert!(
            approved_pair_in_table(&local_table, ROUTE, host, pre, host, wrong_format).is_none()
        );
        assert!(approved_pair_in_table(
            &local_table,
            Route {
                exact_pair: 0,
                ..ROUTE
            },
            host,
            pre,
            host,
            post
        )
        .is_none());
    }
}

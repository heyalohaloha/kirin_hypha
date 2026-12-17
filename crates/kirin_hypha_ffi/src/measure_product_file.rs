//! Scalar rows from the very report passed to POST. No audio buffers,
//! no uninitialised/sentinel columns, no conversion from rendered strings.
use super::{super::program::ResultPoint, KirinSignalTrialOwner};
use kirin_measure::{
    measure_auto_inventory::session::bundle::file::{Metric, Part, Receipt},
    measure_presentation::MeasureState::*,
};
use std::{
    ffi::c_void,
    panic::{catch_unwind, AssertUnwindSafe},
    ptr,
};

pub(super) fn sweep_alignment(m: &super::ObservedMetrics) -> Option<f64> {
    if let crate::measure_display_ffi::recipes::Reading::Sweep { lag, .. } = &m.reading {
        Some(*lag)
    } else {
        None
    }
}

pub(super) fn packet(
    part: Part,
    p: &ResultPoint,
    lag_samples: Vec<f64>,
    sweep_alignment_samples: Option<f64>,
) -> Box<(Part, Receipt)> {
    let metrics = metrics(p);
    let receipt = Receipt {
        session: p.session,
        ordinal: p.ordinal,
        plan_id: p.plan,
        pair_epoch: p.generation,
        stage_run: p.run,
        last_take: p.receipt,
        digest: p.digest,
        measured: p.measured,
        missing: p.missing,
        total: p.total,
        finished: p.finished == 1,
        metrics,
        kind: p.kind,
        qualifier: p.qualifier,
        limited_floor: p.gaps & 32 != 0,
        lag_samples,
        sweep_alignment_samples,
    };
    Box::new((part, receipt))
}

/// The metrics of one row. A cell recorded as unavailable carries none: the
/// file accepts an unavailable ordinal only with an empty metric list.
fn metrics(p: &ResultPoint) -> Vec<Metric> {
    let mut metrics = vec![];
    let mut put = |name, unit, v, spread, basis, state| {
        metrics.push(Metric {
            name,
            unit,
            value: (state == Measured).then_some(v),
            spread,
            range: if state == Varying {
                if name == "thd" && p.kind == 11 {
                    Some([p.levels[0][0], p.levels[0][1]])
                } else if p.kind == 21 {
                    let i = match name {
                        "attack_63" => 0,
                        "attack_10_to_90" => 1,
                        "release_63" => 2,
                        _ => 3,
                    };
                    Some([p.levels[0][i], p.levels[2][i]])
                } else {
                    Some([p.low, p.high])
                }
            } else {
                None
            },
            basis,
            state,
        })
    };
    let span = p.high - p.low;
    let status = if span > 0.100000000001 {
        Varying
    } else {
        Measured
    };
    let tone = match p.qualifier {
        1 => Measured,
        2 => Varying,
        3 => BelowFloor,
        4 => OutOfRange,
        _ => NotMeasured,
    };
    let a = p.levels[0];
    match p.kind {
        10 => put("loopback", "samples", p.value, None, "raw", Measured),
        // Missing gain takes are an unavailable cell (measure_product_auto.rs).
        11 | 12 if p.levels[2][3] != 1. => {
            let gain_state = match p.levels[2][4] {
                0. => Measured,
                1. => Varying,
                3. => BelowFloor,
                4. => OutOfRange,
                _ => NotMeasured,
            };
            let gain_spread = matches!(gain_state, Measured | Varying).then_some(span);
            put("gain", "dB", p.value, gain_spread, "aligned", gain_state);
            put("input", "dBFS", p.measured_input, None, "raw", Measured);
            if p.kind == 11 {
                put(
                    "thd",
                    "dB",
                    a[0],
                    match tone {
                        Measured => Some(a[1]),
                        Varying => Some(a[1] - a[0]),
                        _ => None,
                    },
                    "aligned",
                    tone,
                );
            }
        }
        13 => put("min_coherence", "ratio", p.value, None, "aligned", Measured),
        14 | 16 | 17 => put(
            if p.kind == 16 {
                "loudness"
            } else {
                "true_peak"
            },
            if p.kind == 16 { "LU" } else { "dB" },
            p.value,
            Some(span),
            "aligned",
            status,
        ),
        15 => put(
            "history",
            "dB",
            p.value,
            (p.qualifier & 8 == 0).then_some(span),
            "aligned",
            match p.qualifier & 11 {
                0 => Measured,
                1 => History,
                2 => Varying,
                _ => NotMeasured,
            },
        ),
        19 | 26 => {
            put(
                "overshoot",
                "percent",
                p.value,
                Some(span),
                "aligned",
                status,
            );
            let settled = p.qualifier == 1;
            put(
                "settle",
                "ms",
                a[1],
                settled.then_some(a[2] - a[0]),
                "aligned",
                if settled { Measured } else { NotMeasured },
            );
        }
        21 => {
            for (n, key) in [
                "attack_63",
                "attack_10_to_90",
                "release_63",
                "release_10_to_90",
            ]
            .into_iter()
            .enumerate()
            {
                put(
                    key,
                    "ms",
                    p.levels[1][n],
                    Some(p.levels[2][n] - a[n]),
                    "aligned",
                    if p.qualifier & (1 << n) != 0 {
                        Varying
                    } else {
                        Measured
                    },
                );
            }
        }
        23 => {
            put("sweep_measured", "count", p.value, None, "raw", Measured);
            put("sweep_valid", "count", p.low, None, "raw", Measured);
            put("sweep_total", "count", p.high, None, "raw", Measured);
        }
        25 => {
            let qualified = if (2..=5).contains(&p.qualifier) {
                Measured
            } else {
                NotMeasured
            };
            put("harmonic_peak", "dBc", p.value, None, "aligned", qualified);
            put(
                "harmonic_order",
                "order",
                f64::from(p.qualifier),
                None,
                "raw",
                qualified,
            );
            put(
                "harmonic_input",
                "Hz",
                p.measured_input,
                None,
                "raw",
                qualified,
            );
        }
        27 | 28 | 30 => put(
            if p.kind == 30 { "thdn" } else { "thd" },
            "dB",
            p.value,
            matches!(tone, Measured | Varying).then_some(span),
            "aligned",
            tone,
        ),
        29 => put("noise_floor", "dBFS", p.value, Some(span), "raw", Measured),
        32..=35 => put(
            "direct",
            "count",
            f64::from(p.qualifier),
            None,
            "raw",
            Measured,
        ),
        40..=42 => put("excess", "dBc", p.value, Some(span), "aligned", status),
        _ => (), // an unavailable cell has its own reason, never a default 0
    };
    metrics
}

// Private to this POST binary, never a SignalBridgeV1 or PRE handle.
// Caller has reclaimed both ports and holds ownerService exclusively.
#[no_mangle]
unsafe extern "C" fn kirin_hypha_auto_take_part(owner: *mut KirinSignalTrialOwner) -> *mut c_void {
    catch_unwind(AssertUnwindSafe(|| {
        unsafe { owner.as_mut() }
            .and_then(|o| o.product.as_mut())
            .and_then(|capture| capture.phase.file_part.take())
            .map_or(ptr::null_mut(), |p| Box::into_raw(p).cast())
    }))
    .unwrap_or(std::ptr::null_mut())
}
#[no_mangle]
unsafe extern "C" fn kirin_hypha_auto_free_part(p: *mut c_void) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !p.is_null() {
            drop(unsafe { Box::from_raw(p.cast::<(Part, Receipt)>()) });
        }
    }));
}

#[cfg(test)]
mod tests {
    use super::*;

    fn names(p: &ResultPoint) -> Vec<&'static str> {
        metrics(p).iter().map(|m| m.name).collect()
    }

    #[test]
    fn missing_gain_takes_leave_the_unavailable_row_without_metrics() {
        for kind in [11, 12] {
            let mut p = ResultPoint {
                kind,
                ..Default::default()
            };
            for state in [2., 3., 4.] {
                p.levels[2][3] = 1.;
                p.levels[2][4] = state;
                assert!(metrics(&p).is_empty(), "kind {kind} gain state {state}");
            }
            p.levels[2] = [0.; 5];
            let full: &[&str] = if kind == 11 {
                &["gain", "input", "thd"]
            } else {
                &["gain", "input"]
            };
            assert_eq!(names(&p), full, "kind {kind} with every take");
            p.levels[2][4] = 3.;
            assert_eq!(
                names(&p),
                full,
                "kind {kind} below floor with every take keeps its row"
            );
        }
    }
}

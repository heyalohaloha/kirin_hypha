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

pub(in super::super) fn sweep_alignment(m: &super::ObservedMetrics) -> Option<f64> {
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
    auto_low: Vec<Metric>,
) -> Box<(Part, Receipt)> {
    let metrics = metrics_with_auto_low(p, auto_low);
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
        kind: file_kind(p),
        qualifier: saved_qualifier(p),
        limited_floor: p.gaps & 32 != 0,
        lag_samples,
        sweep_alignment_samples,
    };
    Box::new((part, receipt))
}

// Kind, extra LOW rows and the basis text of a row.
include!("measure_product_file_rows.rs");

include!("measure_product_file_floor.rs");

/// The metrics of one row. A cell recorded as unavailable carries none: the
/// file accepts an unavailable ordinal only with an empty metric list.
pub(in super::super) fn metrics(p: &ResultPoint) -> Vec<Metric> {
    if let Some(rows) = unsettled_input_range(p) {
        return rows;
    }
    let mut metrics = vec![];
    let mut put = |name, unit, v, spread, basis, state| {
        metrics.push(Metric {
            name,
            unit,
            value: (state == Measured).then_some(v),
            spread,
            range: if (40..=42).contains(&p.kind) && matches!(state, Measured | Varying) {
                Some([p.low, p.high])
            } else if state == Varying {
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
        5 | 9 if p.kind != 11 && p.low.is_finite() && p.high.is_finite() && p.low < p.high => {
            Varying
        }
        3 => BelowFloor,
        4 => OutOfRange,
        _ => NotMeasured,
    };
    let a = p.levels[0];
    match p.kind {
        // A number only when it is one delay; otherwise the range of what was
        // seen (`ResultPoint::sync`).
        10 => match p.qualifier {
            0 => put("loopback", "samples", p.value, Some(span), "raw", Measured),
            1 => put("loopback", "samples", p.value, None, "raw", Varying),
            3 => put(
                "loopback",
                "samples",
                p.value,
                None,
                "raw: the delay differs by frequency",
                Varying,
            ),
            4 => put(
                "loopback",
                "samples",
                p.value,
                None,
                "raw: no single delay (insufficient bands)",
                NotMeasured,
            ),
            5 => put(
                "loopback",
                "samples",
                0.,
                None,
                "raw: DELAY UNSTABLE",
                DelayUnstable,
            ),
            _ => put(
                "loopback",
                "samples",
                p.value,
                None,
                "raw: no single delay (two arrivals, or a delay that differs by frequency)",
                Varying,
            ),
        },
        // Missing gain takes are an unavailable cell (measure_product_auto.rs).
        11 | 12 if p.levels[2][3] != 1. => {
            let gain_state = match p.levels[2][4] {
                0. => Measured,
                // 5: still settling. Only the range is kept.
                1. | 5. => Varying,
                9. if p.low.is_finite() && p.high.is_finite() && p.high > p.low && span <= 1. => {
                    Varying
                }
                3. => BelowFloor,
                4. => OutOfRange,
                _ => NotMeasured,
            };
            let gain_spread = matches!(gain_state, Measured | Varying).then_some(span);
            let near = p.kind == 12 && p.qualifier & 5 == 5;
            let basis = if near {
                "reference: nearly settled static gain"
            } else {
                "aligned"
            };
            put(
                "gain",
                "dB",
                p.value,
                gain_spread,
                gain_reason_basis(p.levels[2][4] as u32, gain_state, basis),
                gain_state,
            );
            put("input", "dBFS", p.measured_input, None, "raw", Measured);
            if p.kind == 12 && p.qualifier & 4 != 0 {
                put(
                    "tail_window_delta",
                    "dB",
                    p.levels[2][2],
                    None,
                    "two adjacent 100 ms gain windows",
                    Measured,
                );
            }
            if p.kind == 12 && p.peak == 0. && p.levels[1][4] >= 1. {
                let fit = p.levels[1][4] == 3.;
                let basis = if fit && p.qualifier & 2 != 0 {
                    "reference: fit includes nearly settled static points; not compressor settings"
                } else if fit {
                    "observed steady response in this run; not compressor settings"
                } else if p.levels[1][4] == 1. {
                    "same run static grid incomplete or varying"
                } else {
                    "settled transfer does not uniquely resolve a compressor"
                };
                let estimate = if fit { Measured } else { NotMeasured };
                put(
                    "compressor_threshold",
                    "dBFS",
                    p.levels[1][0],
                    None,
                    basis,
                    estimate,
                );
                put(
                    "compressor_ratio",
                    ":1",
                    p.levels[1][1],
                    None,
                    basis,
                    estimate,
                );
                let knee = fit && p.levels[1][3] == 1.;
                put(
                    "compressor_knee",
                    "dB",
                    p.levels[1][2],
                    None,
                    if fit && !knee {
                        "knee narrower than supported spacing or unresolved"
                    } else {
                        basis
                    },
                    if knee { Measured } else { NotMeasured },
                );
            }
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
                    reason_basis(
                        if p.qualifier == 2 { 1 } else { p.qualifier },
                        tone,
                        "aligned",
                    ),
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
        // HISTORY keeps value empty; its signed delta is exported from the same
        // conditioning medians in Observation.history; in HISTORY, spread spans six takes.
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
        49 => put(
            "gain_change",
            "dB",
            p.value,
            Some(span),
            "aligned",
            Measured,
        ),
        21 => {
            for (n, key, limit) in [
                (0, "attack_63", "attack_63_at_most"),
                (1, "attack_10_to_90", "attack_10_to_90_at_most"),
                (2, "release_63", "release_63_at_most"),
                (3, "release_10_to_90", "release_10_to_90_at_most"),
            ] {
                if p.qualifier & (1 << (4 + n / 2)) != 0 {
                    let why = "this direction has no resolved gain transition on three takes";
                    put(key, "ms", 0., None, why, NotMeasured);
                    continue;
                }
                if p.qualifier & (1 << (6 + n)) != 0 {
                    let why = "faster than the 1 ms window; only the upper limit is known";
                    put(key, "ms", 0., None, why, NotMeasured);
                    let basis = "upper limit: the true time is no longer than this";
                    put(limit, "ms", p.levels[1][n], None, basis, Measured);
                    continue;
                }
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
            let timing = p.levels[1][4] as u8;
            if timing & 4 != 0 {
                for (n, key, i) in [(1, "compressor_attack", 0), (2, "compressor_release", 2)] {
                    // Not varying, not missing, not merely an upper limit.
                    let unread = (1 << i) | (1 << (4 + i / 2)) | (1 << (6 + i));
                    let resolved = timing & n != 0 && p.qualifier & unread == 0;
                    put(
                        key,
                        "ms",
                        p.levels[1][i],
                        resolved.then(|| p.levels[2][i] - a[i]),
                        if resolved {
                            "observed 63% crossing on three takes; not the device control time"
                        } else {
                            "repeat varies or sampling does not resolve a single transition"
                        },
                        if resolved { Measured } else { NotMeasured },
                    );
                }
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
            let peak_state = if p.qualifier == super::super::spectral::HARMONICS_BELOW_FLOOR {
                BelowFloor
            } else {
                qualified
            };
            // Never a blank row: say why no order was named.
            let basis = if matches!(peak_state, NotMeasured) {
                "no harmonic order was steady over three takes at any frequency"
            } else {
                "aligned"
            };
            put("harmonic_peak", "dBc", p.value, None, basis, peak_state);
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
            reason_basis(
                if p.qualifier == 2 { 1 } else { p.qualifier },
                tone,
                "aligned",
            ),
            tone,
        ),
        29 if p.qualifier == 3 => put(
            "noise_floor",
            "dBFS",
            p.value,
            None,
            "BELOW -144.49 dBFS (measurement limit)",
            BelowFloor,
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
        40..=42 => {
            let state = match (p.levels[0][0], p.levels[0][1]) {
                (1., 0.) => Measured,
                (2., 0. | 1. | 5. | 9.)
                    if p.low.is_finite() && p.high.is_finite() && p.low < p.high =>
                {
                    Varying
                }
                (0., 1.) => BelowFloor,
                _ => NotMeasured,
            };
            put(
                "excess",
                "dBc",
                p.value,
                matches!(state, Measured | Varying).then_some(span),
                total_reason_basis(p.levels[0][1], state),
                state,
            );
        }
        _ => (), // an unavailable cell has its own reason, never a default 0
    };
    if let Some(bound) = tone_floor_bound(p) {
        put(
            if p.kind == 30 {
                "thdn_at_most"
            } else {
                "thd_at_most"
            },
            "dB",
            bound,
            None,
            "upper limit: the true distortion is no higher than this",
            Measured,
        );
    }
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
#[path = "measure_product_file_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "measure_product_low_profile_file_tests.rs"]
mod low_profile_file_tests;

#[cfg(test)]
#[path = "measure_auto_compressor_file_tests.rs"]
mod compressor_file_tests;

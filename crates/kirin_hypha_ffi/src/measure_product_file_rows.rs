/// The clip warning bit of a True Peak row is evidence for the screen only.
fn saved_qualifier(p: &ResultPoint) -> u32 {
    if matches!(p.kind, 14 | 17) {
        p.qualifier & 3
    } else {
        p.qualifier
    }
}

/// The kind written to the file. Readers of kind 20 take any non-zero
/// qualifier as "no stable burst", so a step that ends near zero is written as
/// its own kind; they show no card for it rather than a wrong one.
fn file_kind(p: &ResultPoint) -> u32 {
    if p.kind == 20 && p.qualifier == 2 {
        50
    } else {
        p.kind
    }
}

fn metrics_with_auto_low(p: &ResultPoint, extras: Vec<Metric>) -> Vec<Metric> {
    let mut output = metrics(p);
    // The low takes have rows of their own. An unavailable one stays empty.
    if matches!(p.kind, 45..=47) && p.qualifier == 0 {
        output.extend(extras);
        return output;
    }
    // The accepted ordinary gain row is the only carrier. It keeps its
    // leading metric/state, and an unavailable ordinal remains empty.
    if p.kind == 11 && !output.is_empty() && p.hz == 101. && p.peak == -24. {
        output.extend(extras);
    }
    output
}

// Only a level point's gain carries 7: elsewhere 7 is a qualifier of its own.
fn gain_reason_basis(
    code: u32,
    state: kirin_measure::measure_presentation::MeasureState,
    original: &'static str,
) -> &'static str {
    match (code, state) {
        (7, NotMeasured) => "take_too_short_for_one_value",
        _ => reason_basis(code, state, original),
    }
}

// The existing basis field preserves the cause without adding a schema field.
fn reason_basis(
    code: u32,
    state: kirin_measure::measure_presentation::MeasureState,
    original: &'static str,
) -> &'static str {
    match (code, state) {
        (1, Varying) => "range_moved_while_recording",
        (5, Varying) => "range_still_settling",
        (8 | 9, NotMeasured) => "noise_too_large_for_one_value",
        (9, Varying) => "range_noise_while_recording",
        _ => original,
    }
}

// A residual total has its own code for noise (2); the screens already say so.
fn total_reason_basis(
    code: f64,
    state: kirin_measure::measure_presentation::MeasureState,
) -> &'static str {
    reason_basis(if code == 2. { 8 } else { code as u32 }, state, "aligned")
}

// The UI shows the input RMS range, not a settled gain, for qualifier 1.
fn unsettled_input_range(p: &ResultPoint) -> Option<Vec<Metric>> {
    (p.kind == 18 && p.qualifier == 1 && p.low.is_finite() && p.high.is_finite() && p.low <= p.high)
        .then(|| {
            vec![Metric {
                name: "unsettled_input_range",
                unit: "dBFS",
                value: None,
                spread: None,
                range: Some([p.low, p.high]),
                basis: "unsettled",
                state: NotMeasured,
            }]
        })
}

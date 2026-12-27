use super::{tone, Reading, VerifiedTake};
use kirin_measure::{
    measure_auto_inventory::session::bundle::file::Metric,
    measure_low_band::{stereo_in_band, waveform_bias, MonoFold},
    measure_presentation::MeasureState::{Measured, NotMeasured, Varying},
};

const CARRIER: usize = 101; // Geometry of the existing 100 Hz third-octave center.
const PLAN_LEVEL: i32 = -24_000;
const MIN_MONO_CARRIER_PEAK: f64 = 0.001; // Fixed scope of this report, not a noise estimate.

pub(in super::super) fn analyse(
    reading: &Reading,
    takes: &[VerifiedTake],
    rate: u32,
) -> Vec<Metric> {
    if let Reading::LowTake(family) = reading {
        let takes: Vec<_> = takes.iter().map(|t| (t.source(), &t.post[..])).collect();
        return kirin_measure::measure_low_takes::rows(*family, &takes, rate);
    }
    let Reading::Grid(g) = reading else {
        return Vec::new();
    };
    if g.key.bin != CARRIER || g.key.input_mdbfs != PLAN_LEVEL || g.hz != CARRIER as f64 {
        return Vec::new();
    }
    let [a, b, c] = takes else {
        return Vec::new();
    };
    // This label is scoped to the selected existing cell, not an entire band.
    // No unsynchronised window or non-repeatable gain is used as a number.
    let windows = [a, b, c].map(|t| ProfileTake {
        post: &t.post,
        stereo_post: &t.stereo_post,
        channels: t.sealed.channels(),
    });
    profile(
        windows,
        rate,
        matches!(g.gain, tone::Repeatability::Measured { .. }),
    )
}

struct ProfileTake<'a> {
    post: &'a [f32],
    stereo_post: &'a [f32],
    channels: usize,
}

fn unavailable(name: &'static str, unit: &'static str, basis: &'static str) -> Metric {
    Metric {
        name,
        unit,
        value: None,
        spread: None,
        range: None,
        basis,
        state: NotMeasured,
    }
}

fn repeated_value(
    name: &'static str,
    unit: &'static str,
    basis: &'static str,
    missing: &'static str,
    values: [Option<f64>; 3],
    tolerance: f64,
) -> Metric {
    let [Some(a), Some(b), Some(c)] = values else {
        return unavailable(name, unit, missing);
    };
    let mut v = [a, b, c];
    if v.iter().any(|n| !n.is_finite()) {
        return unavailable(name, unit, missing);
    }
    v.sort_by(f64::total_cmp);
    let spread = v[2] - v[0];
    if spread > tolerance {
        return Metric {
            name,
            unit,
            value: None,
            spread: Some(spread),
            range: Some([v[0], v[2]]),
            basis,
            state: Varying,
        };
    }
    Metric {
        name,
        unit,
        value: Some(v[1]),
        spread: Some(spread),
        range: None,
        basis,
        state: Measured,
    }
}

// Harmonics, high-band modulation and attack/release are not rows of this item:
// their own low takes (FULL) measure them, and an absent row is not a result.
fn profile(observations: [ProfileTake<'_>; 3], rate: u32, stable: bool) -> Vec<Metric> {
    const M: &str = "low_mono_sum";
    const B: &str = "waveform_bias";
    let whole = (8_000..=384_000).contains(&rate)
        && observations.iter().all(|t| t.post.len() == rate as usize);
    if !stable || !whole {
        return vec![
            unavailable(M, "dB", "no_repeatable_low_tone"),
            unavailable(B, "FS", "no_repeatable_low_tone"),
        ];
    }
    let folds = observations.each_ref().map(|t| projected_mono(t, rate));
    let mono = if folds.iter().all(|f| *f == MonoFold::CompleteCancellation) {
        unavailable(
            M,
            "dB",
            "aligned_complete_cancellation_at_101_hz_no_finite_db",
        )
    } else {
        repeated_value(
            M,
            "dB",
            "aligned_101_hz_fundamental",
            "no_two_channel_101_hz_observation",
            folds.map(|f| {
                if let MonoFold::Decibels(x) = f {
                    Some(x)
                } else {
                    None
                }
            }),
            0.1,
        )
    };
    let bias = repeated_value(
        B,
        "FS",
        "raw_post_channel_mean_at_101_hz",
        "no_steady_unfiltered_post_samples",
        observations.each_ref().map(|t| steady_bias(t.post, rate)),
        0.001,
    );
    vec![mono, bias]
}

fn steady_bias(samples: &[f32], rate: u32) -> Option<f64> {
    // Whole carrier cycles in each half: half a second holds 50.5 of them, and
    // the odd half cycle alone reads as a shift that is not there.
    let carrier = CARRIER as f64 / f64::from(rate);
    let cycles = (samples.len() as f64 * carrier / 2.).floor();
    let half = (cycles / carrier).round() as usize;
    // The full integer-cycle window is the mean authority. A rising/falling
    // offset must not be averaged to an apparent zero.
    let first = waveform_bias(&samples[..half])?.mean_dc;
    let last = waveform_bias(&samples[samples.len().checked_sub(half)?..])?.mean_dc;
    if (first - last).abs() > 0.002 {
        return None;
    }
    waveform_bias(samples).map(|v| v.mean_dc)
}

fn projected_mono(t: &ProfileTake<'_>, rate: u32) -> MonoFold {
    if t.channels != 2 || t.stereo_post.len() != 2 * rate as usize {
        return MonoFold::Missing;
    }
    let mut left = [0.0_f64; 2];
    let mut right = left;
    let step = std::f64::consts::TAU * CARRIER as f64 / f64::from(rate);
    for (i, frames) in t.stereo_post.as_chunks::<2>().0.iter().enumerate() {
        let (s, c) = (i as f64 * step).sin_cos();
        left[0] += c * f64::from(frames[0]);
        left[1] += s * f64::from(frames[0]);
        right[0] += c * f64::from(frames[1]);
        right[1] += s * f64::from(frames[1]);
    }
    let k = 2. / f64::from(rate);
    if [left, right].iter().any(|x| {
        let peak = k * x[0].hypot(x[1]);
        !peak.is_finite() || peak < MIN_MONO_CARRIER_PEAK
    }) {
        return MonoFold::Missing;
    }
    // Four equally spaced phase samples of the measured fundamental preserve
    // both moments of that bin; unequal bandwidth or separate takes are not mixed.
    let cycle = |x: [f64; 2]| [x[0], x[1], -x[0], -x[1]].map(|v| (k * v) as f32);
    stereo_in_band(&cycle(left), &cycle(right)).map_or(MonoFold::Missing, |row| row.mono_fold)
}

#[cfg(test)]
#[path = "measure_auto_low_profile_tests.rs"]
mod tests;

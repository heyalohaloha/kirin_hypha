//! Saved rows of the three low-frequency takes. Non-RT. Each row is either a
//! value repeated on all three takes, or the stated reason there is none.
use crate::measure_auto_inventory::session::{bundle::file::Metric, Family};
use crate::measure_low_band::{
    controlled_high_band_modulation, gain_transition_bounds, HighBandEnvelope, ModulationControl,
    ModulationRejection,
};
use crate::measure_presentation::MeasureState::{
    self as State, BelowFloor, Measured, NotMeasured, Varying,
};
use crate::measure_probe_signal::program::low;
use std::num::NonZeroU64;

/// Source and returned samples of one take, aligned, one body long.
pub type Take<'a> = (&'a [f32], &'a [f32]);

const HARMONICS: (&str, &str) = ("low_harmonics", "dBc");
const MODULATION: (&str, &str) = ("high_band_modulation", "dB");
const ATTACK: (&str, &str) = ("low_attack_and_release", "ms");
const RELEASE: (&str, &str) = ("low_release", "ms");

/// Allowed difference between the three takes.
pub const HARMONIC_TOLERANCE_DB: f64 = 0.5;
pub const MODULATION_TOLERANCE_DB: f64 = 0.1;
/// Gain change below this between the two levels is "no change".
pub const STEP_CHANGE_DB: f64 = 0.5;
const SETTLED_DB: f64 = 0.1;
/// Ten dB above the largest quiet bin, never below -140 dBFS.
const FLOOR_MARGIN: f64 = 3.162_277_66;
const FLOOR_LEAST: f64 = 1.0e-7;

/// Rows for one low family; empty for any other.
pub fn rows(family: Family, takes: &[Take<'_>], rate: u32) -> Vec<Metric> {
    match family {
        Family::LowHarmonics => vec![harmonics_row(takes, rate)],
        Family::LowModulation => vec![modulation_row(takes, rate)],
        Family::LowStep => step_rows(takes, rate),
        _ => Vec::new(),
    }
}

fn row(
    (name, unit): (&'static str, &'static str),
    basis: &'static str,
    state: State,
    value: Option<f64>,
) -> Metric {
    Metric {
        name,
        unit,
        value,
        spread: None,
        range: None,
        basis,
        state,
    }
}

fn three<'a>(takes: &[Take<'a>], frames: usize) -> Option<[Take<'a>; 3]> {
    let takes: [Take<'a>; 3] = takes.try_into().ok()?;
    takes
        .iter()
        .all(|(a, b)| {
            a.len() == frames && b.len() == frames && a.iter().chain(*b).all(|v| v.is_finite())
        })
        .then_some(takes)
}

fn repeated(
    id: (&'static str, &'static str),
    basis: &'static str,
    mut values: [f64; 3],
    tolerance: f64,
) -> Metric {
    values.sort_by(f64::total_cmp);
    let [low, middle, high] = values;
    let spread = high - low;
    if !low.is_finite() || !middle.is_finite() || !high.is_finite() || !spread.is_finite() {
        return row(id, "nonfinite_repeat_observation", NotMeasured, None);
    }
    let measured = spread <= tolerance;
    let mut m = row(
        id,
        basis,
        if measured { Measured } else { Varying },
        measured.then_some(middle),
    );
    m.spread = Some(spread);
    m.range = (!measured).then_some([low, high]);
    m
}

/// Peak amplitude of one whole-cycle bin.
fn amplitude(window: &[f32], cycles: u32) -> f64 {
    let step = std::f64::consts::TAU * f64::from(cycles) / window.len() as f64;
    let (mut re, mut im) = (0.0, 0.0);
    for (n, &v) in window.iter().enumerate() {
        let (s, c) = (step * n as f64).sin_cos();
        re += f64::from(v) * c;
        im += f64::from(v) * s;
    }
    2. * f64::hypot(re, im) / window.len() as f64
}

/// Largest of orders 2 to 10 over the tones, and whether every tone came back.
/// `Err` when none did; `None` when every order of those that did stayed under
/// its own quiet floor.
fn worst_harmonic(post: &[f32], rate: u32) -> Result<(Option<f64>, bool), ()> {
    let parts = low::harmonic_parts(rate);
    let quiet = &post[parts[0].window.clone()];
    let mut worst: Option<f64> = None;
    let (mut any, mut all) = (false, true);
    for (part, hz) in parts.iter().skip(1).zip(low::HARMONIC_TONES_HZ) {
        // Each order has its own quiet bin: hum under one order says nothing
        // about another.
        let floors: [f64; 9] = std::array::from_fn(|i| {
            let quiet = amplitude(quiet, (i as u32 + 2) * hz);
            (quiet * FLOOR_MARGIN).max(FLOOR_LEAST)
        });
        let window = &post[part.window.clone()];
        let fundamental = amplitude(window, hz);
        // A tone removed by the chain (or buried) has no dBc to speak of.
        if fundamental < floors.iter().copied().fold(0., f64::max) * 100. {
            all = false;
            continue;
        }
        any = true;
        for (k, floor) in (2..).zip(floors) {
            let found = amplitude(window, k * hz);
            if found > floor {
                let dbc = 20. * (found / fundamental).log10();
                worst = Some(worst.map_or(dbc, |w| w.max(dbc)));
            }
        }
    }
    any.then_some((worst, all)).ok_or(())
}

fn harmonics_row(takes: &[Take<'_>], rate: u32) -> Metric {
    // Orders and tones are fixed; the fold separation holds only for a rate
    // that shares no factor with any tone.
    const BASIS: &str = "largest of orders 2-10 at 41/61/101/157 Hz over the same take's quiet \
                         floor; tones share no factor with the rate; three takes within 0.5 dB";
    let none = |why| row(HARMONICS, why, NotMeasured, None);
    if low::HARMONIC_TONES_HZ
        .iter()
        .any(|&f| rate.is_multiple_of(f))
    {
        return none("fold_products_share_bins_at_this_rate");
    }
    let Some(takes) = three(takes, low::harmonic_parts(rate)[4].all.end) else {
        return none("no_low_tone_take");
    };
    let found = takes.map(|(_, post)| worst_harmonic(post, rate));
    let [Ok(a), Ok(b), Ok(c)] = found else {
        return none("no_low_fundamental_returned");
    };
    // "Nothing found" is a result only when every tone was read; a value from
    // the tones that did come back stands, and says it is from those alone.
    let complete = a.1 && b.1 && c.1;
    let basis = if complete {
        BASIS
    } else {
        "largest of orders 2-10 of the 41/61/101/157 Hz tones that returned, over the same \
         take's quiet floor; some tones did not return"
    };
    match [a.0, b.0, c.0] {
        [Some(a), Some(b), Some(c)] => repeated(HARMONICS, basis, [a, b, c], HARMONIC_TOLERANCE_DB),
        [None, None, None] if complete => row(HARMONICS, BASIS, BelowFloor, None),
        [None, None, None] => none("some_low_tones_did_not_return"),
        _ => row(
            HARMONICS,
            "harmonic_above_floor_on_some_takes_only",
            Varying,
            None,
        ),
    }
}

/// The window without its low-tone fundamental, which would otherwise leak into
/// the short envelope windows and read as a swing.
fn without_low(window: &[f32]) -> Vec<f32> {
    // The window is one second, so the low tone's bin is its frequency.
    let step = std::f64::consts::TAU * f64::from(low::LOW_HZ) / window.len() as f64;
    let (mut re, mut im) = (0.0, 0.0);
    for (n, &v) in window.iter().enumerate() {
        let (s, c) = (step * n as f64).sin_cos();
        re += f64::from(v) * c;
        im += f64::from(v) * s;
    }
    let k = 2. / window.len() as f64;
    window
        .iter()
        .enumerate()
        .map(|(n, &v)| {
            let (s, c) = (step * n as f64).sin_cos();
            (f64::from(v) - k * (re * c + im * s)) as f32
        })
        .collect()
}

/// Hann-weighted 2 ms amplitude of the high tone every 1 ms.
fn envelope(window: &[f32], rate: u32) -> (Vec<f32>, u32) {
    let length = (rate / 500) as usize;
    let hop = (rate / 1000).max(1) as usize;
    let weights: Vec<f64> = (0..length)
        .map(|i| 0.5 - 0.5 * (std::f64::consts::TAU * (i as f64 + 0.5) / length as f64).cos())
        .collect();
    let total: f64 = weights.iter().sum();
    let step = std::f64::consts::TAU * f64::from(low::HIGH_HZ) / f64::from(rate);
    let out = window
        .windows(length)
        .step_by(hop)
        .map(|chunk| {
            let (mut re, mut im) = (0.0, 0.0);
            for (i, (&v, w)) in chunk.iter().zip(&weights).enumerate() {
                let (s, c) = (step * i as f64).sin_cos();
                re += w * f64::from(v) * c;
                im += w * f64::from(v) * s;
            }
            (2. * f64::hypot(re, im) / total) as f32
        })
        .collect();
    (out, hop as u32)
}

/// The swing the low tone adds: only what repeats at its multiples (up to
/// 480 Hz, the envelope's own limit) counts, and what the high tone alone
/// already had there is taken away as a complex number, phase and all. The
/// parts start a whole number of low periods apart, so the phases compare.
fn added_swing_db(alone: &[f32], both: &[f32], hop: u32, rate: u32) -> f64 {
    let turn = std::f64::consts::TAU * f64::from(low::LOW_HZ) * f64::from(hop) / f64::from(rate);
    let relative = |envelope: &[f32], order: f64| {
        let (mut mean, mut re, mut im) = (0.0, 0.0, 0.0);
        for (n, &v) in envelope.iter().enumerate() {
            let at = std::f64::consts::TAU * (n as f64 + 0.5) / envelope.len() as f64;
            let (w, v) = (0.5 - 0.5 * at.cos(), f64::from(v));
            let (s, c) = (turn * order * n as f64).sin_cos();
            mean += w * v;
            re += w * v * c;
            im += w * v * s;
        }
        (2. * re / mean, 2. * im / mean)
    };
    let parts: [(f64, f64); 8] = std::array::from_fn(|i| {
        let order = (i + 1) as f64;
        let ((a, b), (c, d)) = (relative(both, order), relative(alone, order));
        (a - c, b - d)
    });
    // One low period is enough: every part repeats in it.
    let (mut lowest, mut highest) = (1.0_f64, 1.0_f64);
    for step in 0..2048 {
        let phase = std::f64::consts::TAU * f64::from(step) / 2048.;
        let value = parts.iter().enumerate().fold(1.0, |sum, (i, (re, im))| {
            let (s, c) = (phase * (i + 1) as f64).sin_cos();
            sum + re * c + im * s
        });
        (lowest, highest) = (lowest.min(value), highest.max(value));
    }
    20. * (highest / lowest.max(1.0e-6)).log10()
}

fn depth(post: &[f32], rate: u32) -> Result<f64, &'static str> {
    let [high, low_only, both] =
        low::modulation_parts(rate).map(|p| envelope(&without_low(&post[p.window]), rate));
    let mut sorted = high.0.clone();
    sorted.sort_by(f32::total_cmp);
    let level = sorted.get(sorted.len() / 2).copied().unwrap_or(0.);
    if level < 1.0e-5 {
        return Err("no_high_tone_returned_at_5000_hz");
    }
    let take = |control, id, amplitudes| HighBandEnvelope {
        control,
        trial_id: NonZeroU64::MIN.saturating_add(id),
        stimulus_grid: NonZeroU64::MIN,
        relative_first_frame: 0,
        sample_rate_hz: rate,
        hop_frames: high.1,
        amplitudes,
    };
    controlled_high_band_modulation(
        &take(ModulationControl::HighOnly, 0, &high.0),
        &take(ModulationControl::LowOnly, 1, &low_only.0),
        &take(ModulationControl::Both, 2, &both.0),
        f64::from(low::LOW_HZ),
        f64::from(low::HIGH_HZ),
        level / 32.,
        0.2,
    )
    .map(|_| added_swing_db(&high.0, &both.0, high.1, rate))
    .map_err(|why| match why {
        ModulationRejection::HighOnlyUnstable => "high_tone_alone_is_not_steady",
        ModulationRejection::DirectHighBandEnergy => "low_tone_alone_reaches_5000_hz",
        ModulationRejection::MixedBelowFloor => "high_tone_vanishes_under_the_low_tone",
        _ => "high_band_observation_invalid",
    })
}

fn modulation_row(takes: &[Take<'_>], rate: u32) -> Metric {
    const BASIS: &str = "swing of the 5000 Hz envelope that repeats with the 60 Hz under it, \
                         what the high tone alone had taken away; three takes within 0.1 dB";
    let none = |why| row(MODULATION, why, NotMeasured, None);
    let Some(takes) = three(takes, low::modulation_parts(rate)[2].all.end) else {
        return none("no_low_and_high_take");
    };
    match takes.map(|(_, post)| depth(post, rate)) {
        [Ok(a), Ok(b), Ok(c)] => repeated(MODULATION, BASIS, [a, b, c], MODULATION_TOLERANCE_DB),
        [Err(why), ..] | [_, Err(why), _] | [_, _, Err(why)] => none(why),
    }
}

/// Carrier gain of each whole carrier period, POST over PRE.
fn gains(pre: &[f32], post: &[f32], period: usize) -> Option<Vec<f32>> {
    pre.chunks_exact(period)
        .zip(post.chunks_exact(period))
        .map(|(a, b)| {
            let sent = amplitude(a, 1);
            let gain = (amplitude(b, 1) / sent) as f32;
            (sent > 0. && gain.is_finite()).then_some(gain)
        })
        .collect()
}

/// Mean of the last thirty periods, only when all of them agree.
fn plateau(values: &[f32]) -> Option<f32> {
    let tail = values.get(values.len().checked_sub(30)?..)?;
    let mean = tail.iter().copied().map(f64::from).sum::<f64>() / tail.len() as f64;
    (mean.is_finite()
        && mean > 1.0e-4
        && tail
            .iter()
            .all(|v| (20. * (f64::from(*v) / mean).log10()).abs() <= SETTLED_DB))
    .then_some(mean as f32)
}

enum Edge {
    Still,
    Bounds(f64, f64),
}

/// Attack and release are read apart: a release too slow to settle inside the
/// take leaves the attack standing.
type Edges = [Result<Edge, &'static str>; 2];

fn edges(take: Take<'_>, rate: u32) -> Result<Edges, &'static str> {
    let period = (rate / low::LOW_HZ) as usize;
    let g = gains(take.0, take.1, period).ok_or("no_low_carrier_returned")?;
    let parts = low::step_parts(rate).map(|p| p.start / period..p.end / period);
    let level = [0, 1, 2].map(|i| g.get(parts[i].clone()).and_then(plateau));
    let edge = |from: Option<f32>, to: Option<f32>, part: usize| {
        let (Some(from), Some(to)) = (from, to) else {
            return Err("gain_not_settled_before_the_level_changes");
        };
        if (20. * (f64::from(to) / f64::from(from)).log10()).abs() < STEP_CHANGE_DB {
            return Ok(Edge::Still);
        }
        // One settled period before the change leads the envelope.
        let span = &g[parts[part].start - 1..parts[part].end];
        gain_transition_bounds(span, from, to, period as u32, rate)
            .map(|b| Edge::Bounds(b.lower_ms, b.upper_ms))
            .ok_or("gain_change_is_not_one_transition")
    };
    Ok([edge(level[0], level[1], 1), edge(level[1], level[2], 2)])
}

fn edge_row(
    id: (&'static str, &'static str),
    basis: &'static str,
    found: [&Edge; 3],
    period_ms: f64,
) -> Metric {
    let [Edge::Bounds(a, x), Edge::Bounds(b, y), Edge::Bounds(c, z)] = found else {
        return if found.iter().all(|e| matches!(e, Edge::Still)) {
            row(
                id,
                "gain_unchanged_between_minus_30_and_minus_12_dbfs_within_0_5_db",
                BelowFloor,
                None,
            )
        } else {
            row(id, "gain_change_seen_on_some_takes_only", Varying, None)
        };
    };
    let lower = a.min(*b).min(*c);
    let mut upper = [*x, *y, *z];
    upper.sort_by(f64::total_cmp);
    let spread = upper[2] - upper[0];
    // No take can tell the change from an immediate one: only the bound stands.
    if [a, b, c].iter().all(|v| **v <= 0.) {
        // Readings one period apart leave two periods open, not one.
        let mut m = row(
            id,
            if upper[2] <= period_ms + 1.0e-6 {
                "gain_change_faster_than_one_carrier_period_resolution"
            } else {
                "gain_change_not_resolved_only_its_upper_bound_stands"
            },
            BelowFloor,
            None,
        );
        m.range = Some([0., upper[2]]);
        return m;
    }
    let measured = spread <= period_ms + 1.0e-6;
    let mut m = row(
        id,
        basis,
        if measured { Measured } else { Varying },
        measured.then_some(upper[1]),
    );
    m.spread = Some(spread);
    m.range = Some([lower, upper[2]]);
    m
}

fn step_rows(takes: &[Take<'_>], rate: u32) -> Vec<Metric> {
    const UP: &str = "60 Hz gain 10-90% after -30 to -12 dBFS; value is the upper bound, \
                      one carrier period resolution; three takes within one period";
    const DOWN: &str = "60 Hz gain 10-90% after -12 to -30 dBFS; value is the upper bound, \
                        one carrier period resolution; three takes within one period";
    let none = |why| {
        vec![
            row(ATTACK, why, NotMeasured, None),
            row(RELEASE, why, NotMeasured, None),
        ]
    };
    if !rate.is_multiple_of(low::LOW_HZ) {
        return none("carrier_period_is_not_whole_samples_at_this_rate");
    }
    let Some(takes) = three(takes, low::step_parts(rate)[2].end) else {
        return none("no_low_step_take");
    };
    let [a, b, c] = takes.map(|t| edges(t, rate));
    let (a, b, c) = match (a, b, c) {
        (Ok(a), Ok(b), Ok(c)) => (a, b, c),
        (Err(why), ..) | (_, Err(why), _) | (_, _, Err(why)) => return none(why),
    };
    let ms = 1000. / f64::from(low::LOW_HZ);
    [(0, ATTACK, UP), (1, RELEASE, DOWN)]
        .into_iter()
        .map(|(i, id, basis)| match (&a[i], &b[i], &c[i]) {
            (Ok(x), Ok(y), Ok(z)) => edge_row(id, basis, [x, y, z], ms),
            (Err(why), ..) | (_, Err(why), _) | (_, _, Err(why)) => row(id, why, NotMeasured, None),
        })
        .collect()
}

#[cfg(test)]
#[path = "low_takes_tests.rs"]
mod tests;

#[cfg(test)]
mod n1749_low_numeric {
    use super::*;

    #[test]
    fn n1749_unmeasured_nonfinite_pre_and_repeat() {
        let a = [0.25f32, f32::NAN, -0.25];
        let b = [0.25f32, 0.0, -0.25];
        assert!(three(&[(&a[..], &b[..]); 3], 3).is_none());
        assert!(three(&[(&b[..], &b[..]); 3], 3).is_some());
        for input in [[1.0, 2.0, f64::NAN], [-f64::MAX, 0.0, f64::MAX]] {
            let m = repeated(HARMONICS, "test", input, 0.5);
            assert_eq!(m.state, NotMeasured);
            assert!(m.value.is_none() && m.spread.is_none() && m.range.is_none());
        }
        for (limit, id) in [(0.5, HARMONICS), (0.1, MODULATION)] {
            let below = repeated(id, "test", [0.0, limit / 2.0, limit - 1e-8], limit);
            let above = repeated(id, "test", [0.0, limit / 2.0, limit + 1e-8], limit);
            assert_eq!(below.state, Measured);
            assert_eq!(below.value, Some(limit / 2.0));
            assert_eq!(above.state, Varying);
            assert!(above.value.is_none());
        }
    }

    #[test]
    fn n1749_plateau_is_finite_for_finite_large_equal_values() {
        assert_eq!(plateau(&[f32::MAX; 30]), Some(f32::MAX));
        assert_eq!(plateau(&[1.0; 30]), Some(1.0));
        assert_eq!(plateau(&[0.0; 30]), None);
        assert_eq!(plateau(&[f32::NAN; 30]), None);
    }
}

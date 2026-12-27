//! Message-thread payload from the same AUTO owner only. The flag field,
//! not a numeric sentinel, says which bins have observations. Consumers must
//! preserve gaps. An auxiliary PINK reading does not replace a missing sweep.
use super::program::ResultPoint;
use kirin_measure::measure_offline::harmonics::Repeatability;
use kirin_measure::measure_probe_response::{
    log_sweep::{dense::phase_width, MeasuredTrace, FREQ},
    pink::PinkResponse,
    QualifiedSweepObservation as Take, RepeatedGain,
};

fn median(mut data: [f64; 3]) -> Option<f64> {
    if !data.into_iter().all(f64::is_finite) {
        return None;
    }
    data.sort_by(f64::total_cmp);
    Some(data[1])
}
// A RAW phase extent is the aligned transfer with the full witnessed
// sample delay restored at the same native rate, never at the display rate.
pub(super) fn raw_phase(aligned: f64, hz: f64, delay_samples: f64, rate_hz: u32) -> f64 {
    aligned - std::f64::consts::TAU * hz * delay_samples / f64::from(rate_hz)
}

/// Phase (rad) and group delay (ms) of one frequency when the three takes
/// agree on them.
pub(super) fn agreed(takes: [(f64, f64); 3], rate_hz: u32) -> Option<(f64, Option<f64>)> {
    let [a, b, c] = takes;
    let wrap = |v: f64| (v - a.0).sin().atan2((v - a.0).cos());
    if phase_width([a.0, b.0, c.0]) > 0.1_f64.to_radians() {
        return None;
    }
    let angle = a.0 + median([0., wrap(b.0), wrap(c.0)])?;
    // Group delay has its own line: one sample or 0.05 ms, the longer.
    let line = (1000. / f64::from(rate_hz)).max(0.05);
    let delays = [a.1, b.1, c.1];
    let span =
        delays.into_iter().fold(f64::MIN, f64::max) - delays.into_iter().fold(f64::MAX, f64::min);
    Some((angle, median(delays).filter(|_| span <= line)))
}

pub(super) fn sweep(
    out: &mut ResultPoint,
    runs: &[Take; 3],
    gains: &[RepeatedGain],
    trace: &Option<MeasuredTrace>,
    lag: f64,
    rate_hz: u32,
) -> Option<()> {
    let fft_frames = kirin_measure::measure_probe_signal::RESPONSE_FRAMES as usize;
    let df = f64::from(rate_hz) / fft_frames as f64;
    let same_grid = |t: &Take| {
        let b = t.bins();
        b.len() == fft_frames / 2 + 1
            && b.first().is_some_and(|z| z.hz == 0.)
            && b.get(1).is_some_and(|z| z.hz == df)
            && b.last().is_some_and(|z| z.hz == f64::from(rate_hz) / 2.)
    };
    if !(8000..=384_000).contains(&rate_hz)
        || !(0.0..=f64::from(rate_hz) * 2.0).contains(&lag)
        || !runs.iter().all(same_grid)
        || gains.len() != fft_frames / 2 + 1
    {
        return None;
    }
    for (index31, (row, &target)) in out.curve.iter_mut().zip(FREQ.iter()).enumerate() {
        let index = (target / df).round() as usize;
        let Some(center) = runs[0].bins().get(index) else {
            continue;
        };
        row[0] = 1.;
        row[1] = center.hz;
        if runs.iter().any(|t| t.legacy_tail_cut(index31)) {
            row[0] += 64.;
            continue;
        }
        if index == 0
            || index + 1 >= gains.len()
            || !runs.iter().all(|t| t.legacy_resolved(index31))
        {
            continue;
        }
        let RepeatedGain::Measured { gain_db, .. } = gains[index] else {
            continue;
        };
        let phase = |k: usize| -> Option<(f64, f64)> {
            let b = runs[k].bins();
            let p = b[index].phase_radians?;
            Some((p, 1000. * b[index].group_delay_seconds?))
        };
        let [Some(a), Some(b), Some(c)] = [0, 1, 2].map(phase) else {
            continue;
        };

        let Some((angle, group_ms)) = agreed([a, b, c], rate_hz) else {
            continue;
        };
        row[0] += 2.;
        row[3] = angle;
        match group_ms {
            Some(ms) => row[4] = ms,
            None => row[0] += 128., // phase holds, group delay does not
        }
        row[7] = gain_db;
        row[8] = raw_phase(row[3], center.hz, lag, rate_hz);
    }
    // Trace and frequency x are distinct axes. No fictitious silence before arrival.
    if let Some(trace) = trace {
        for (row, [x, v, decay, envelope]) in out.curve.iter_mut().zip(&trace.samples) {
            if let (Some(t), Some(y)) = (x, v) {
                row[0] += 4.;
                row[5] = *t;
                row[6] = *y;
                // Column 2 of a sweep is the envelope, never pink coherence.
                if let Some(e) = envelope.filter(|e| e.is_finite() && *e >= 0.) {
                    row[0] += 16.;
                    row[2] = e;
                }
                if let Some(d) = decay {
                    row[0] += 8.;
                    row[10] = *d;
                }
            }
        }
        // AUTO sweep only. Row 31 has time data but no frequency (31
        // frequencies occupy 0..31). Store timing evidence in its unused
        // frequency slots, leaving the ABI and all timeline fields intact.
        if out.kind == 23 && trace.samples.len() == 32 && FREQ.len() == 31 {
            let last = &mut out.curve[31];
            let fraction = trace.pre_peak_energy_fraction;
            if fraction.is_some() || trace.decay_seconds.is_some() {
                last[0] += 32.; // timing row present, including measured zero
                last[1] = fraction.unwrap_or(-1.); // -1: cannot be told apart
                if let Some(seconds) = trace.decay_seconds {
                    last[3] = 1.; // decay present; absence is not zero seconds
                    last[4] = seconds * 1000.;
                }
            }
        }
        // The non-RT adjunct is a tagged union: only kind 23 is a
        // sweep. A fold result (42) never occupies the same observation.
        if out.kind == 23 && !trace.bands.is_empty() {
            let put = |rows: &mut [[f32; 32]; 32], i: usize, value| rows[i / 32][i % 32] = value;
            // A real last take is not authoritative where the three
            // independently measured responses disagree. Exclude the
            // entire band when even one included frequency is missing.
            let ratio = 2_f64.powf(1. / 6.);
            let qualified = trace
                .bands
                .iter()
                .filter(|band| {
                    let lo = (band.center_hz / ratio / df).ceil() as usize;
                    let hi = (band.center_hz * ratio / df).floor() as usize;
                    gains.get(lo..=hi).is_some_and(|values| {
                        !values.is_empty()
                            && values
                                .iter()
                                .all(|g| matches!(g, RepeatedGain::Measured { .. }))
                    })
                })
                .collect::<Vec<_>>();
            let Some(first) = qualified.first() else {
                return Some(());
            };
            let columns = first.remaining_db.len();
            if !(3..=16).contains(&columns) || qualified.len() > 33 {
                return None;
            }
            put(&mut out.folds, 0, qualified.len() as f32);
            put(&mut out.folds, 1, columns as f32);
            put(&mut out.folds, 2, 512.);
            for (i, band) in qualified.into_iter().enumerate() {
                if band.remaining_db.len() != columns {
                    return None;
                }
                let base = 3 + 18 * i;
                put(&mut out.folds, base, band.center_hz as f32);
                let mut mask = 0u16;
                for (j, reading) in band.remaining_db.iter().enumerate() {
                    if let Some(db) = reading {
                        mask |= 1 << j;
                        put(&mut out.folds, base + j + 2, *db as f32);
                    }
                }
                put(&mut out.folds, base + 1, mask as f32);
            }
        }
    }
    Some(())
}
pub(super) fn pink(out: &mut ResultPoint, rows: &PinkResponse) {
    let mut start = 20u32;
    for (row, &hz) in out.curve.iter_mut().zip(FREQ.iter()) {
        row[0] = 1.;
        row[1] = hz;
        let end = hz.ceil() as u32;
        let min = rows
            .bins
            .iter()
            .filter(|b| b.hz >= start && b.hz <= end)
            .try_fold((1.0_f64, 0u32), |(v, n), b| {
                Some((v.min(b.coherence?), n + 1))
            });
        let count = end - start + 1;
        start = end;
        let left = rows.bins.iter().find(|b| b.hz == hz.floor() as u32);
        let right = rows.bins.iter().find(|b| b.hz == hz.ceil() as u32);
        if let (Some((lo, n)), Some(a), Some(b)) = (min, left, right) {
            if n == count {
                if let (Some(x), Some(y)) = (a.coherence, b.coherence) {
                    row[2] = lo.min(x).min(y);
                    row[0] += 16.;
                }
            }
        }
        if let Some(point) = rows.display_point(hz) {
            if let Some((low, high)) = point.gain_range {
                row[7] = low;
                row[8] = high;
            } else if point.uncertain {
                row[6] = if point.resolution_insufficient {
                    2.
                } else {
                    1.
                };
            } else if let Some((re, im)) = point.h1 {
                let magnitude = re.hypot(im);
                if magnitude > 0. {
                    row[0] += 32.;
                    row[9] = 20. * magnitude.log10();
                    if point.phase_stable {
                        row[3] = im.atan2(re);
                    }
                }
            }
        }
    }
}
pub(super) fn auto_harmonics(
    out: &mut ResultPoint,
    values: &kirin_measure::measure_probe_response::log_sweep::RepeatedOrders,
) -> Option<()> {
    harmonics(out, &values.rows, 25, values.all_in_band_below_floor)
}

// AUTO kind 25 only. 0 is unresolved; 2..=5 identify a measured peak.
pub(super) const HARMONICS_BELOW_FLOOR: u32 = 6;

pub(super) fn harmonics(
    out: &mut ResultPoint,
    values: &[[Repeatability; 4]],
    kind: u32,
    all_in_band_below_floor: bool,
) -> Option<()> {
    if values.len() != FREQ.len() {
        return None;
    }

    let mut peak: Option<(f64, usize, f64)> = None;
    for ((row, &hz), orders) in out.curve.iter_mut().zip(FREQ.iter()).zip(values) {
        row[1] = hz;
        for (i, value) in orders.iter().enumerate() {
            if let Repeatability::Measured { db, .. } = *value {
                if !db.is_finite() {
                    return None;
                }
                row[0] += f64::from(1u32 << i);
                row[2 + i] = db;
                if peak.is_none_or(|x| db > x.0) {
                    peak = Some((db, i + 2, hz));
                }
            }
        }
    }
    out.kind = kind;
    if let Some((db, order, hz)) = peak {
        out.value = db;
        out.low = db;
        out.high = db;
        out.qualifier = order as u32;
        out.measured_input = hz;
    } else {
        out.qualifier = if kind == 25 && all_in_band_below_floor {
            HARMONICS_BELOW_FLOOR
        } else {
            0
        };
    }
    Some(())
}

pub(super) fn column(out: &mut ResultPoint, rows: &[[f64; 11]], kind: u32) -> Option<()> {
    if rows.len() != FREQ.len() || !(32..=35).contains(&kind) || out.count != 3 {
        return None;
    }
    let mut direct = 0;
    for (dst, src) in out.curve.iter_mut().zip(rows) {
        if !src.iter().all(|x| x.is_finite()) {
            return None;
        }
        if src[0] as u32 & 2 != 0 {
            direct += 1;
        }
        *dst = *src;
    }
    if direct == 0 && !rows.iter().any(|r| r[10] == 1. && r[0] as u32 & 16 != 0) {
        return None;
    }
    out.kind = kind;
    out.qualifier = direct;
    Some(())
}

#[cfg(test)]
#[test]
fn product_raw_phase_restores_full_native_delay_with_negative_sign() {
    for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let hz = f64::from(rate) / 8.;
        let lag = 9.25;
        let eq_phase = -0.5;
        let expected = eq_phase - std::f64::consts::PI * 9.25 / 4.;
        assert!((raw_phase(eq_phase, hz, lag, rate) - expected).abs() < 1e-12);
        let wrong = if rate == 48_000 { 96_000 } else { 48_000 };
        assert!((raw_phase(eq_phase, hz, lag, wrong) - expected).abs() > 0.1);
        assert!((raw_phase(eq_phase, hz, -lag, rate) - expected).abs() > 0.1);
        assert!((raw_phase(0., hz, lag, rate) - expected).abs() > 0.1);
        assert_eq!(raw_phase(eq_phase, hz, 0., rate), eq_phase);
    }
}

#[cfg(test)]
#[test]
fn signal_and_auto_pink_use_identical_rows_from_same_pcm() {
    use kirin_measure::measure_export::{Plan, SignalKind, Source, Wrapper};
    use kirin_measure::measure_probe_response::pink::{pink_response, PinkInput};
    use kirin_measure::measure_probe_signal::{Probe, ProbePlan};
    use kirin_measure::measure_result_owner::{MeasureResultOwner, MeasureRunContext};
    use std::num::NonZeroU64;
    let rate = 48000;
    let ticket = MeasureResultOwner::new()
        .unwrap()
        .begin(MeasureRunContext {
            project_hash: "pink-equivalence".into(),
            pre_instance_id: "pre".into(),
            post_instance_id: "post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: rate,
            buffer_frames: 512,
            source: Source::Signal,
            plan: Plan {
                id: "pink".into(),
                signal: Some(SignalKind::Pink),
                seed: Some(18101),
                levels_dbfs: vec![-18.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: 192000,
                repeats: 3,
                delay_samples: None,
                calibration_id: None,
            },
        })
        .unwrap();
    let table = ProbePlan {
        rate_hz: rate,
        seed: 18101,
        sync_peak_dbfs: None,
        probe: Probe::Pink {
            frames: 192000,
            peak_dbfs: -18.,
        },
    }
    .build_offline()
    .unwrap();
    let x = table.samples();
    let y = x.iter().map(|v| (2. * v).tanh() / 2.).collect::<Vec<_>>();
    let takes = [1, 2, 3].map(|id| PinkInput {
        ticket,
        capture: NonZeroU64::new(id).unwrap(),
        pre: x,
        post: &y,
        lag_samples: 0.,
    });
    let rows = pink_response(takes, rate).unwrap();
    let mut signal = ResultPoint::default();
    let mut auto = ResultPoint::default();
    signal.pink(&rows, 7).unwrap();
    auto.pink(&rows, 13).unwrap();
    for (a, b) in signal.curve.iter().zip(auto.curve.iter()).take(31) {
        assert_eq!(a.map(f64::to_bits), b.map(f64::to_bits));
    }
    assert!(signal.curve.iter().take(31).any(|r| r[0] as u32 & 32 != 0));
}

#[cfg(test)]
#[test]
fn the_three_takes_must_agree_over_their_whole_width() {
    let ms = |samples: f64| 1000. * samples / 48_000.;
    let deg = |v: f64| v.to_radians();
    let take = |angle: f64, samples: f64| (deg(angle), ms(samples));
    // Each is within 0.1 degrees of the first, yet the three span 0.18.
    let wide = [take(0., 0.), take(-0.09, 0.), take(0.09, 0.)];
    assert_eq!(agreed(wide, 48_000), None);
    // Three different group delays have no one value; the phase still has one.
    let spread = [take(0., 0.), take(0., 2.), take(0., 4.)];
    assert_eq!(agreed(spread, 48_000), Some((0., None)));
    let close = [take(0., 0.), take(0.04, 0.5), take(-0.05, 1.)];
    let (angle, group) = agreed(close, 48_000).unwrap();
    assert!(angle.abs() < 1e-12 && (group.unwrap() - ms(0.5)).abs() < 1e-12);
    // Across the wrap at 180 degrees the width is still the small one.
    let edge = [take(179.99, 0.), take(-179.98, 0.), take(179.97, 0.)];
    assert!(agreed(edge, 48_000).is_some());
    // At a low rate one sample is the longer of the two lines.
    let low = [(0., 0.), (0., 0.1), (0., 0.12)];
    assert!(agreed(low, 8_000).unwrap().1.is_some());
}

/// Numbers audit 1, counter-example 23: phases 0, -0.09 and +0.09 degrees
/// (width 0.18), group delays 0, 2 and 4 samples.
#[cfg(test)]
#[test]
fn numbers1_counter_23_spread_takes_give_no_single_value() {
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let ms = |samples: f64| 1000. * samples / f64::from(rate);
        let take = |deg: f64, samples: f64| (deg.to_radians(), ms(samples));
        let phase = agreed([take(0., 0.), take(-0.09, 0.), take(0.09, 0.)], rate);
        let delay = agreed([take(0., 0.), take(0., 2.), take(0., 4.)], rate);
        println!("NUM1\t23\t{rate}\tphase {phase:?}\tdelay {delay:?}\ttruth: no one value");
        assert_eq!(phase, None);
        // Group delay keeps its own line (one sample or 0.05 ms, the longer):
        // from 88.2 kHz up, four samples are inside it and one value is given.
        let inside = ms(4.) <= ms(1.).max(0.05);
        assert_eq!(delay.and_then(|v| v.1).is_some(), inside);
    }
}

//! Message-thread payload from the same AUTO owner only. The flag field,
//! not a numeric sentinel, says which bins have observations. Consumers must
//! preserve gaps. An auxiliary PINK reading does not replace a missing sweep.
use super::program::ResultPoint;
use kirin_measure::measure_offline::harmonics::Repeatability;
use kirin_measure::measure_probe_response::{
    log_sweep::{MeasuredTrace, FREQ},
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
pub(super) fn sweep(
    out: &mut ResultPoint,
    runs: &[Take; 3],
    gains: &[RepeatedGain],
    trace: &Option<MeasuredTrace>,
    lag: f64,
) -> Option<()> {
    let df = runs[0].bins().get(1)?.hz;
    if df <= 0. || !lag.is_finite() {
        return None;
    }
    for (row, &target) in out.curve.iter_mut().zip(FREQ.iter()) {
        let index = (target / df).round() as usize;
        let Some(center) = runs[0].bins().get(index) else {
            continue;
        };
        row[0] = 1.;
        row[1] = center.hz;
        if index == 0 || index + 1 >= gains.len() {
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

        let wrap = |v: f64| (v - a.0).sin().atan2((v - a.0).cos());
        if wrap(b.0).abs() > 0.1_f64.to_radians() || wrap(c.0).abs() > 0.1_f64.to_radians() {
            continue;
        }
        row[0] += 2.;
        row[3] = a.0 + median([0., wrap(b.0), wrap(c.0)])?;
        row[4] = median([a.1, b.1, c.1])?;
        row[7] = gain_db;
        row[8] = row[3]
            - std::f64::consts::TAU * center.hz * lag
                / (df * (runs[0].bins().len() - 1) as f64 * 2.);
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
            if let Some(fraction) = trace.pre_peak_energy_fraction {
                last[0] += 32.; // pre-peak fraction present, including measured zero
                last[1] = fraction;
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
        let Some((lo, n)) = min else { continue };
        if n != count {
            continue;
        }
        let left = rows.bins.iter().find(|b| b.hz == hz.floor() as u32);
        let right = rows.bins.iter().find(|b| b.hz == hz.ceil() as u32);
        if let (Some(a), Some(b)) = (left, right) {
            if let (Some(x), Some(y)) = (a.coherence, b.coherence) {
                row[2] = lo.min(x).min(y);
                row[0] += 16.;
                if let (Some((re, im)), true) = (a.h1, a.hz == b.hz) {
                    let magnitude = re.hypot(im);
                    if magnitude > 0. {
                        row[0] += 32.;
                        row[9] = 20. * magnitude.log10();
                        row[3] = im.atan2(re);
                    }
                }
            }
        }
    }
}
pub(super) fn harmonics(
    out: &mut ResultPoint,
    values: &[[Repeatability; 4]],
    kind: u32,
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
                if peak.map_or(true, |x| db > x.0) {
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
        out.qualifier = 0;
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
    if direct == 0 {
        return None;
    }
    out.kind = kind;
    out.qualifier = direct;
    Some(())
}

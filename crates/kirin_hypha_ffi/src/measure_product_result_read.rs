//! Reads one finished SIGNAL result point for POST. Only a quiesced trial of
//! the current receipt and plan is reported; nothing is substituted.
use super::*;

fn read_result(owner: &KirinSignalTrialOwner) -> Option<ResultPoint> {
    let p = owner.product.as_ref()?;
    if owner.control.stopped {
        return None;
    }
    if p.automatic == 1 {
        return p.phase.report.filter(|r| {
            r.receipt == p.spec.pair.take
                && r.plan == p.spec.pair.plan
                && r.session != 0
                && r.ordinal != 0
                && r.run == p.spec.pair.run
                && r.generation == p.spec.pair.generation
                && [r.value, r.low, r.high, r.hz, r.peak]
                    .into_iter()
                    .all(f64::is_finite)
        });
    }
    let Schedule::Finished(metrics) = &p.phase.schedule else {
        return None;
    };
    let last = metrics.receipts.last()?;
    if metrics.ticket != p.binding.ticket()
        || metrics.route != p.binding.trial().route
        || metrics.recipe_id.get() != p.spec.pair.plan
        || last.id.get() != p.spec.pair.take
    {
        return None;
    }
    let mut out = ResultPoint {
        run: p.spec.pair.run,
        plan: p.spec.pair.plan,
        receipt: last.id.get(),
        generation: p.spec.pair.generation,
        count: metrics.receipts.len() as u32,
        ..Default::default()
    };
    match &metrics.reading {
        Reading::Sync { lag_samples } if out.count == 3 => {
            out.kind = 4;
            out.value = *lag_samples;
        }
        Reading::Levels { trials, true_peak } if out.count == 3 => {
            out.levels(trials, p.spec.pair.pre.host.rate, metrics)?;
            out.kind = if *true_peak { 6 } else { 5 };
        }
        Reading::Pink(rows) if out.count == 3 => {
            if rows.ticket != metrics.ticket
                || !rows
                    .capture
                    .iter()
                    .copied()
                    .eq(metrics.receipts.iter().map(|c| c.id))
            {
                return None;
            }
            out.pink(rows, 7)?;
        }
        Reading::Excess(Some(_)) if out.count == 3 => {
            super::super::auto::controls::excess(&mut out, &metrics.reading, None)?
        }
        Reading::Excess(None) if out.count == 3 => out.kind = 43,
        Reading::UnqualifiedSweep if out.count == 3 => out.kind = 14,
        Reading::Column(Some(rows)) if out.count == 3 => {
            super::super::spectral::column(&mut out, rows, 32)?
        }
        Reading::Column(None) if out.count == 3 => out.kind = 36,
        Reading::ToneGroup(Some(tones)) if out.count == 3 => {
            super::super::auto::controls::pack(&mut out, tones, 27)?
        }
        Reading::ToneGroup(None) if out.count == 3 => out.kind = 31,
        Reading::Orders(rows) if out.count == 3 => {
            super::super::spectral::harmonics(&mut out, rows, 15)?
        }
        Reading::Sweep {
            observations, gain, ..
        } if out.count == 3 => out.sweep(observations, gain, 13)?,
        Reading::StaticGap(input, spread) if out.count == 3 => {
            out.kind = 8;
            out.measured_input = *input;
            if let Some([min, max]) = *spread {
                out.low = min;
                out.high = max;
                out.qualifier = 1;
            }
        }
        Reading::TimeStep(Some(x)) if out.count == 3 => {
            out.time_step(x.percent, x.milliseconds, x.waveform.as_deref(), 9)?
        }
        Reading::TimeStep(None) if out.count == 3 => out.kind = 10,
        Reading::AttackRelease(Some(times)) if out.count == 3 => {
            out.dynamic(&times.crossings, times.rms.as_deref(), 11)?
        }
        Reading::AttackRelease(None) if out.count == 3 => out.kind = 12,
        Reading::Grid(g) if out.count == 3 => {
            out.hz = g.hz;
            out.measured_input = g.measured_pre_peak_dbfs;
            out.distortion(&g.thd, p.spec.pair.pre.host.rate)?;
            match g.gain {
                Repeatability::Measured { db, .. } => {
                    out.kind = 1;
                    out.value = db;
                    out.low = db;
                    out.high = db;
                }
                Repeatability::Varying { min_db, max_db } => {
                    out.kind = 2;
                    out.low = min_db;
                    out.high = max_db;
                    // Report the observed median, not the midpoint of a range.
                    let mut actual = [0.; 3];
                    for (i, v) in metrics.receipts.iter().enumerate() {
                        actual[i] = v.gain_db?;
                    }
                    actual.sort_by(f64::total_cmp);
                    out.value = actual[1];
                }
                _ => return None,
            }
        }
        Reading::Level { sent, returned } if out.count == 1 => {
            out.kind = 3;
            out.low = sent.final_lufs_m?;
            out.high = returned.final_lufs_m?;
            out.value = out.high - out.low;
        }
        _ => return None,
    }
    if metrics.limited_floor && matches!(out.kind, 13 | 15 | 32) {
        out.gaps |= 32;
    }
    [out.hz, out.value, out.low, out.high]
        .iter()
        .all(|x| x.is_finite())
        .then_some(out)
}

/// # Safety
/// Quiesced native trial with an exclusively writable, full-sized POD output.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_result(
    owner: *const KirinSignalTrialOwner,
    point: *mut ResultPoint,
    bytes: u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if point.is_null()
            || !point.is_aligned()
            || bytes as usize != std::mem::size_of::<ResultPoint>()
        {
            return 0;
        }
        let Some(p) = (unsafe { owner.as_ref() }).and_then(read_result) else {
            return 0;
        };
        unsafe { point.write(p) };
        1
    }))
    .unwrap_or(0)
}

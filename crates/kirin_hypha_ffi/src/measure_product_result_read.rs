//! Reads one finished SIGNAL result point for POST. Only a quiesced trial of
//! the current receipt and plan is reported; nothing is substituted.
use super::*;

#[path = "measure_product_signal_file.rs"]
mod signal_file;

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
        Reading::Sync(read) if out.count == 3 => {
            out.sync(read, 4)?;
            out.sync_clock(metrics);
        }
        Reading::Levels {
            trials,
            true_peak,
            post_clip_warning,
        } if out.count == 3 => {
            out.levels(trials, p.spec.pair.pre.host.rate, metrics)?;
            if *true_peak && *post_clip_warning {
                out.qualifier |= 4;
            }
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
        Reading::Excess(Some(x)) if out.count == 3 && x.reason_code != 0 => {
            // Same stopped/no-single receipt, never a default scalar.
            out.kind = 43;
            out.qualifier = x.reason_code;
        }
        Reading::Excess(Some(_)) if out.count == 3 => {
            super::super::auto::controls::excess(&mut out, &metrics.reading, None)?
        }
        Reading::Excess(None) if out.count == 3 => out.kind = 43,
        Reading::UnqualifiedSweep if out.count == 3 => out.kind = 14,
        Reading::ClockUnstableSweep if out.count == 3 => {
            out.kind = 14;
            out.qualifier = 2;
        }
        Reading::Column(Some(rows)) if out.count == 3 => {
            super::super::spectral::column(&mut out, rows, 32)?
        }
        Reading::Column(None) if out.count == 3 => out.kind = 36,
        Reading::ToneGroup(Some(tones)) if out.count == 3 => {
            super::super::auto::controls::pack(&mut out, tones, 27)?
        }
        Reading::ToneGroup(None) if out.count == 3 => out.kind = 31,
        Reading::Orders(orders) if out.count == 3 => {
            super::super::spectral::harmonics(&mut out, &orders.rows, 15, false)?
        }
        Reading::Sweep {
            observations, gain, ..
        } if out.count == 3 => out.sweep(observations, gain, 13)?,
        Reading::StaticGap(
            input,
            spread,
            crate::measure_display_ffi::recipes::StaticTail::Legacy,
        ) if out.count == 3 => {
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
        Reading::TimeStepNearZero if out.count == 3 => {
            out.kind = 10;
            out.qualifier = 2;
        }
        Reading::AttackRelease(Some(times)) if out.count == 3 => out.dynamic(times, 11)?,
        Reading::AttackRelease(None) if out.count == 3 => out.kind = 12,
        Reading::GainUnchanged(change) if out.count == 3 => out.gain_unchanged(*change),
        Reading::Grid(g) if out.count == 3 => {
            out.hz = g.hz;
            out.measured_input = g.measured_pre_peak_dbfs;
            out.distortion(&g.thd, g.thd_limit_db, p.spec.pair.pre.host.rate)?;
            out.gain(g);
            match (g.gain, g.unrested) {
                (Repeatability::Measured { db, .. }, _) => {
                    out.kind = 1;
                    out.low = db;
                    out.high = db;
                }
                (Repeatability::Varying { .. }, why) => {
                    out.kind = 2;
                    // Report the observed median, not the midpoint of a range.
                    // A point with a reason has no one number at all.
                    if why.is_none() {
                        let mut actual = [0.; 3];
                        for (i, v) in metrics.receipts.iter().enumerate() {
                            actual[i] = v.gain_db?;
                        }
                        actual.sort_by(f64::total_cmp);
                        out.value = actual[1];
                    }
                }
                // Noise: a finished point whose gain has only a reason.
                (_, Some(_)) => out.kind = 2,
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
    // Below the floor the screen says the bound, not a value. The analyser's own
    // limit is already in place (grid) or in `value` (two tones); the source
    // tone replaces it only when it has a bound of its own.
    if out.qualifier == 3 && matches!(out.kind, 1 | 2 | 27) {
        if let Some(limit) = metrics.limit_db {
            out.levels[0][0] = limit;
        } else if out.kind == 27 {
            out.levels[0][0] = out.value;
        }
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

/// New version 1 display-only output. The ordinary PINK result must still be current.
/// # Safety: quiesced owner, exclusive aligned full-sized output.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_dense_sweep(
    owner: *const KirinSignalTrialOwner,
    output: *mut super::super::dense::DenseRead,
    version: u32,
    bytes: u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if version != 1
            || bytes as usize != std::mem::size_of::<super::super::dense::DenseRead>()
            || output.is_null()
            || !output.is_aligned()
        {
            return 0;
        }
        let Some(owner) = (unsafe { owner.as_ref() }) else {
            return 0;
        };
        let Some(report) = read_result(owner) else {
            return 0;
        };
        let Some(dense) = owner
            .product
            .as_ref()
            .and_then(|p| p.phase.dense_report.as_ref())
            .filter(|d| d.matches(&report))
        else {
            return 0;
        };
        unsafe { output.write((**dense).clone()) };
        1
    }))
    .unwrap_or(0)
}

/// The sweep's added frequencies of the result that is current now.
/// # Safety: quiesced owner, exclusive aligned full-sized output.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_added_points(
    owner: *const KirinSignalTrialOwner,
    output: *mut super::super::added::AddedRead,
    version: u32,
    bytes: u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if version != 1
            || bytes as usize != std::mem::size_of::<super::super::added::AddedRead>()
            || output.is_null()
            || !output.is_aligned()
        {
            return 0;
        }
        let Some(owner) = (unsafe { owner.as_ref() }) else {
            return 0;
        };
        let Some(report) = read_result(owner) else {
            return 0;
        };
        let Some(added) = owner
            .product
            .as_ref()
            .and_then(|p| p.phase.added_report.as_ref())
            .filter(|a| a.matches(&report))
        else {
            return 0;
        };
        unsafe { output.write((**added).clone()) };
        1
    }))
    .unwrap_or(0)
}

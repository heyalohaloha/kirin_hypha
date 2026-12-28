use super::*;

// Observation for a real, already prepared first pilot. This consumes no
// lease, starts nothing, publishes no samples and cannot carry qualification
// from V1 to another host, press, capture or run.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_first_pilot_return_seen(
    owner: *const KirinSignalTrialOwner,
    run: u64,
    capture_id: u64,
    press: u64,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(p) = (unsafe { owner.as_ref() }).and_then(|owner| owner.product.as_ref()) else {
            return false;
        };
        let Some(c) = p.capture.as_ref() else {
            return false;
        };
        let current = p.binding.trial();
        let observed = NativePilotObservation {
            active_run: p.spec.pair.run,
            active_capture: p.spec.pair.take,
            active_press: p.phase.press.map_or(0, NonZeroU64::get),
            capture_exact: c.binding() == p.binding && c.capture_id().get() == capture_id,
            initial_stage: matches!(p.phase.schedule, Schedule::Safety(_))
                && current.ordinal == 1
                && current.peak_cdbfs == -6000,
            automatic: p.automatic == 1,
            actual_write_and_return: p.phase.armed
                && p.phase.span.is_some()
                && p.observed_delay.is_some()
                && c.host_span().is_some()
                && c.samples().is_some(),
        };
        observed.matches(run, capture_id, press)
    }))
    .unwrap_or(false)
}

#[derive(Clone, Copy)]
struct NativePilotObservation {
    active_run: u64,
    active_capture: u64,
    active_press: u64,
    capture_exact: bool,
    initial_stage: bool,
    automatic: bool,
    actual_write_and_return: bool,
}

impl NativePilotObservation {
    fn matches(self, run: u64, capture: u64, press: u64) -> bool {
        run != 0
            && capture != 0
            && press != 0
            && self.active_run == run
            && self.active_capture == capture
            && self.active_press == press
            && self.capture_exact
            && self.initial_stage
            && self.automatic
            && self.actual_write_and_return
    }
}

#[cfg(test)]
#[path = "measure_product_native_return_tests.rs"]
mod tests;

// Loudest returned sample against the loudest emitted one. A right-only or
// side take keeps its level in the second channel of the program.
pub(super) fn return_gain_db(table: &ProbeTable, returned: &[f32]) -> Option<f32> {
    let peak = |pcm: &[f32]| {
        pcm.iter()
            .try_fold(0_f32, |m, s| s.is_finite().then_some(m.max(s.abs())))
    };
    let right = table.right_samples().map_or(Some(0.0), peak)?;
    let source = peak(table.samples())?.max(right);
    Some(20.0 * (peak(returned)? / source).log10())
}

/// PRE to POST gain around 1 kHz only, from band power: broadband noise in the
/// chain or a change far from 1 kHz does not move it, and neither does delay.
pub(super) fn reference_gain_db(
    table: &ProbeTable,
    rate: u32,
    returned: &[f32],
    channels: usize,
) -> Option<f64> {
    let power = |pcm: &[f32], step: usize, skip: usize| {
        (0..47).fold(0_f64, |sum, k| {
            let w = std::f64::consts::TAU * f64::from(890 + 5 * k) / f64::from(rate);
            let (turn, feed) = (2. * w.cos(), pcm.iter().skip(skip).step_by(step));
            let (a, b) = feed.fold((0_f64, 0_f64), |(a, b), &x| {
                (f64::from(x) + turn * a - b, a)
            });
            sum + a * a + b * b - turn * a * b
        })
    };
    let source = power(table.samples(), 1, 0);
    let post = (0..channels)
        .map(|c| power(returned, channels, c))
        .fold(0_f64, f64::max);
    let db = 10. * (post / source).log10();
    db.is_finite().then_some(db)
}

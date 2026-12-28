//! POST service status reads for the SIGNAL product: marker change and the
//! current stage. None of them grants permission.

use super::*;

/// # Safety
/// Exclusive service path, after reclamation. This is a terminal reason,
/// never a substitute for a valid read, an authorisation or a delay value.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_marker_changed(
    owner: *const KirinSignalTrialOwner,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        (unsafe { owner.as_ref() })
            .and_then(|o| o.product.as_ref())
            .is_some_and(|p| p.phase.origin.changed)
    }))
    .unwrap_or(false)
}

impl ProductCapture {
    /// The offer outlived its 180 seconds while it waited for a press that never came.
    /// An automatic successor is not waiting for one.
    pub(in super::super) fn expired_unpressed(&self) -> bool {
        !self.phase.armed && self.continuation() == 0 && self.reader.deadline_passed()
    }
}

/// Why this take can no longer be read: 1 PRE stopped inside its own program,
/// 2 the capture was lost or the control ended it, 3 it was read and only waits
/// for the chain to fall quiet, 0 while it may still finish. Only a reason to withdraw the pair at once; it never returns POST's output.
///
/// # Safety
/// POST's exclusive service path, with a live owner or null.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_withdrawn(owner: *const KirinSignalTrialOwner) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(o) = (unsafe { owner.as_ref() }).filter(|o| o.product.is_some()) else {
            return 0;
        };
        if o.control.post_control.pre_stopped_short() {
            1
        } else if o.control.stopped {
            2
        } else {
            u8::from(o.control.post_control.only_the_tail_is_left()) * 3
        }
    }))
    .unwrap_or(0)
}

fn auto_plan_label_minutes(seconds: f64) -> u32 {
    if seconds < 600.0 {
        // Rounded up: real hosts take longer than the planning sum (QUICK was
        // seen at 6 min 11 s to about 7 min), so the label must not say less.
        (seconds / 60.0).ceil() as u32
    } else {
        (seconds / 300.0).round() as u32 * 5
    }
}
#[cfg(test)]
#[test]
fn fixed_full_margin_forecast_keeps_about_thirty_minutes() {
    for seconds in [1800.0, 1808.989, 1815.0] {
        assert_eq!(auto_plan_label_minutes(seconds), 30);
    }
}
/// Expected minutes of an AUTO list (0 quick, 1 full), for its label only.
#[no_mangle]
pub extern "C" fn kirin_hypha_auto_plan_minutes(plan: u32) -> u32 {
    std::panic::catch_unwind(|| {
        use kirin_measure::measure_auto_inventory::session::{estimate::plan_seconds, AutoPlan};
        static MINUTES: [std::sync::OnceLock<u32>; 2] =
            [std::sync::OnceLock::new(), std::sync::OnceLock::new()];
        AutoPlan::from_wire(plan).map_or(0, |chosen| {
            *MINUTES[plan as usize]
                // A label, not a promise: whole minutes rounded up for the short
                // list, five-minute steps above ten.
                .get_or_init(|| auto_plan_label_minutes(plan_seconds(chosen, false)))
        })
    })
    .unwrap_or(0)
}

/// # Safety
/// POST's exclusive service path. UI reporting never grants permission.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_stage(
    owner: *const KirinSignalTrialOwner,
    ordinal: *mut u8,
    limit: *mut i16,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if ordinal.is_null() || limit.is_null() || !limit.is_aligned() {
            return false;
        }
        let Some(data) = (unsafe { owner.as_ref() }).and_then(|o| o.product.as_ref()) else {
            return false;
        };
        let trial = data.binding.trial();
        unsafe {
            ordinal.write(trial.ordinal);
            limit.write(trial.peak_cdbfs);
        }
        true
    }))
    .unwrap_or(false)
}

// Additive read-only sideband. SignalBridgeV1, Status and NativeResult stay unchanged.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct ProductCurrentItemV1 {
    pair: u64,
    plan: u64,
    native_run: u64,
    take: u64,
    preparation: u64,
    clock: u64,
    list: u64,
    stamp: u64,
    program_hz: f64,
    ordinal: u32,
    level_cdbfs: i16,
    family: u8,
    phase: u8,
}
const _: () = assert!(std::mem::size_of::<ProductCurrentItemV1>() == 80);
const _: () = assert!(std::mem::align_of::<ProductCurrentItemV1>() == 8);

/// # Safety
/// Both pointers are valid or null; live owner on POST's exclusive non-RT service path.
/// The caller independently checks its live POST lease and PRE write proof for this take.
/// On an inactive, unloaded or revoked take the destination is not touched.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_current_item(
    owner: *const KirinSignalTrialOwner,
    out: *mut ProductCurrentItemV1,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if out.is_null() || !out.is_aligned() || owner.is_null() || !owner.is_aligned() {
            return false;
        }
        let Some(item) = (unsafe { owner.as_ref() }).and_then(current_item) else {
            return false;
        };
        unsafe { out.write(item) };
        true
    }))
    .unwrap_or(false)
}

fn current_item(owner: &KirinSignalTrialOwner) -> Option<ProductCurrentItemV1> {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    let p = owner.product.as_ref()?;
    if owner.control.stopped
        || owner.control.post_control.pre_stopped_short()
        || owner.control.post_control.only_the_tail_is_left()
        || p.automatic != 1
        || !p.phase.armed
        || p.phase.press.is_none()
        || p.phase.origin.changed
        || p.delivered
    {
        return None;
    }
    let Schedule::Body(body) = &p.phase.schedule else {
        return None;
    };
    let stamp = body.current_mark(&p.spec, p.binding)?;
    let recipe = p.phase.journey.as_ref()?.current_recipe(p)?;
    let first_dynamic = Family::LowStep as u8 + 1;
    let (family, hz, level) = match recipe.recipe.cell {
        Cell::Single(family) => (family as u8, 0.0, 0),
        Cell::Gain(..) => (
            first_dynamic,
            recipe.recipe.actual_hz,
            recipe.recipe.level_cdbfs,
        ),
        Cell::Static(..) => (
            first_dynamic + 1,
            recipe.recipe.actual_hz,
            recipe.recipe.level_cdbfs,
        ),
        Cell::HistoryGain(..) => (first_dynamic + 2, 0.0, 0),
        Cell::HistoryStatic(..) => (first_dynamic + 3, 0.0, 0),
    };
    let keys = p.spec.pair;
    if [
        keys.generation,
        keys.plan,
        keys.run,
        keys.take,
        p.spec.preparation,
        keys.clock,
    ]
    .contains(&0)
        || (family == first_dynamic || family == first_dynamic + 1)
            && (!hz.is_finite() || hz <= 0.0 || !(-12000..=0).contains(&level))
    {
        return None;
    }
    Some(ProductCurrentItemV1 {
        pair: keys.generation,
        plan: keys.plan,
        native_run: keys.run,
        take: keys.take,
        preparation: p.spec.preparation,
        clock: keys.clock,
        list: recipe.point.run.get(),
        stamp,
        program_hz: hz,
        ordinal: recipe.point.ordinal,
        level_cdbfs: level,
        family,
        phase: 1, // active only; inactive phases have no current item
    })
}

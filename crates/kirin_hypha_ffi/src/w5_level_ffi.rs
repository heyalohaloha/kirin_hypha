//! Independent LEVEL display acquisition. Never mutates or supplies a shared TIME packet.
use super::*;
use kirin_measure::watch_playback_pass::w5::W5Binding;

#[repr(C)]
pub struct KirinW5LevelDelta {
    values: [f64; 4],
    measurement_epoch: u64,
    meter_generation: u64,
    observed_frames: u64,
    binding_revision: u64,
    post_ticket: u64,
    pre_generation: u64,
    pre_pdc_generation: u64,
    post_pdc_generation: u64,
    remaining_ms: u32,
    mask: u8,
    reserved: [u8; 3],
}

/// # Safety
/// Editor only. Non-null pointers reference a live engine, immutable current native binding,
/// and one writable output. A false return does not publish a packet.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_w5_level_delta(
    handle: *const KirinHyphaEngine,
    binding: *const W5Binding,
    post_ticket: u64,
    measurement_epoch: u64,
    meter_generation: u64,
    observed_frames: u64,
    out: *mut KirinW5LevelDelta,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        poll_w5(
            handle,
            binding,
            post_ticket,
            measurement_epoch,
            meter_generation,
            observed_frames,
            out,
            std::ptr::null_mut(),
        )
    }))
    .unwrap_or(false)
}

/// # Safety
/// Like the ordinary W5 poll; a non-null endpoint must be one writable i64.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_w5_level_delta_watch(
    handle: *const KirinHyphaEngine,
    binding: *const W5Binding,
    post_ticket: u64,
    measurement_epoch: u64,
    meter_generation: u64,
    observed_frames: u64,
    out: *mut KirinW5LevelDelta,
    endpoint: *mut i64,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        poll_w5(
            handle,
            binding,
            post_ticket,
            measurement_epoch,
            meter_generation,
            observed_frames,
            out,
            endpoint,
        )
    }))
    .unwrap_or(false)
}

#[allow(clippy::too_many_arguments)]
unsafe fn poll_w5(
    handle: *const KirinHyphaEngine,
    binding: *const W5Binding,
    post_ticket: u64,
    measurement_epoch: u64,
    meter_generation: u64,
    observed_frames: u64,
    out: *mut KirinW5LevelDelta,
    endpoint: *mut i64,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let (Some(engine), Some(binding), Some(out)) = (
            unsafe { handle.as_ref() },
            unsafe { binding.as_ref() },
            unsafe { out.as_mut() },
        ) else {
            return false;
        };
        // Active is only the last worker snapshot. The callback may already
        // have stopped before that worker gets its next tick; reject stale
        // W5 directly through the existing shared 400 ms heartbeat evaluator.
        if !engine.heartbeat_live() {
            return false;
        }
        let Some(before) = authority(engine) else {
            return false;
        };
        let Some(exact) = before.pair.exact.as_ref() else {
            return false;
        };
        if before.role != Some(PluginDataRole::Post)
            || before.signal != KIRIN_SIGNAL_STATE_ACTIVE
            || before.audition_active
            || engine.is_recording()
            || !before.pair.selection_intent
            || binding.binding_revision != exact.generation
            || binding.claim != before.claim
        {
            return false;
        }
        let Ok(owner) = uuid::Uuid::parse_str(&before.owner) else {
            return false;
        };
        let (a, b) = owner.as_u64_pair();
        if binding.post_owner != [a, b] {
            return false;
        }
        let Some(exchange) = engine.meter_delta_history.as_ref() else {
            return false;
        };
        let now = Instant::now();
        let Some(delta) = exchange.w5_level_delta(binding, post_ticket, now) else {
            return false;
        };
        if delta.post_span.epoch != measurement_epoch
            || delta.post_span.generation != meter_generation
            || delta.post_span.token != before.span_token
            || delta.post_observed != observed_frames
            || authority(engine).as_ref() != Some(&before)
            || engine.is_recording()
        {
            return false;
        }
        let remaining_ms = delta.remaining(Instant::now()).as_millis() as u32;
        if remaining_ms == 0 {
            return false;
        }
        let mut packet = KirinW5LevelDelta {
            values: [0.0; 4],
            measurement_epoch,
            meter_generation,
            observed_frames,
            binding_revision: binding.binding_revision,
            post_ticket,
            pre_generation: delta.pre_generation,
            pre_pdc_generation: delta.pre_pdc_generation,
            post_pdc_generation: delta.post_pdc_generation,
            remaining_ms,
            mask: 0,
            reserved: [0; 3],
        };
        for (index, value) in delta.values.into_iter().enumerate() {
            if let Some(value) = value.filter(|value| value.is_finite()) {
                packet.mask |= 1 << index;
                packet.values[index] = value;
            }
        }
        if packet.mask == 0 || !engine.heartbeat_live() {
            return false;
        }
        *out = packet;
        if let Some(endpoint) = unsafe { endpoint.as_mut() } {
            *endpoint = delta.project_endpoint;
        }
        true
    }))
    .unwrap_or(false)
}

pub(super) fn watch_timing(
    frame: &KirinW5LevelDelta,
    endpoint: i64,
    delay: u32,
    carried_at: Instant,
) -> Option<kirin_measure::watch_link::TimeW5Input> {
    if frame.remaining_ms == 0
        || frame.remaining_ms > 1000
        || frame.mask == 0
        || frame.pre_pdc_generation == 0
        || frame.post_pdc_generation == 0
    {
        return None;
    }
    Some(kirin_measure::watch_link::TimeW5Input {
        until: carried_at + std::time::Duration::from_millis(u64::from(frame.remaining_ms)),
        endpoint,
        delay,
        values: std::array::from_fn(|i| ((frame.mask & (1 << i)) != 0).then_some(frame.values[i])),
    })
}

#[cfg(test)]
#[path = "w5_level_ffi_tests.rs"]
mod tests;

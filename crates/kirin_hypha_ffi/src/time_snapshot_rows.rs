//! Per-strip view of the already qualified TIME history in one packet.
use kirin_measure::meter_history::{
    reduce_time_history, MeterHistoryEntry, MeterHistoryResolution, TimeHistoryCountOverflow,
};
use std::borrow::Cow;

pub(super) fn for_target(
    is_delta: bool,
    local: Vec<MeterHistoryEntry>,
    qualified_delta: &[MeterHistoryEntry],
    capacity: u32,
    resolution: MeterHistoryResolution,
) -> Result<Cow<'_, [MeterHistoryEntry]>, TimeHistoryCountOverflow> {
    if !is_delta {
        return Ok(Cow::Owned(local));
    }
    let capacity = capacity as usize;
    // time_comparison produced this range through the checked reducer at
    // the larger of the two requested capacities. Reuse its exact means
    // and evidence if the result already fits this strip.
    if qualified_delta.len() <= capacity {
        return Ok(Cow::Borrowed(qualified_delta));
    }
    reduce_time_history(qualified_delta, capacity, resolution).map(Cow::Owned)
}

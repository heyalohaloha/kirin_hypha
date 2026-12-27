//! Only the current matching RUN summary is eligible for an optional Watch fact.
use super::*;
use kirin_measure::watch_link::RunSummaryInput;

#[repr(C)]
pub struct KirinWatchRunSummaryV1 {
    epoch: u64,
    generation: u64,
    run: u64,
    first: u64,
    last: u64,
    observations: u64,
    rate: u32,
    channels: u8,
    exact_timeline: u8,
    reserved: [u8; 2],
    range: [[f64; 3]; 4],
    maximum_true_peak: f64,
    clip_events: [u64; 2],
}

/// # Safety
/// The handle must be live. A non-null packet must be a readable ABI-sized RUN payload.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_run_summary(
    handle: *mut KirinHyphaEngine,
    payload: *const KirinWatchRunSummaryV1,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let row = if size == std::mem::size_of::<KirinWatchRunSummaryV1>()
            && engine.heartbeat_live()
            && !engine.is_recording()
        {
            unsafe { payload.as_ref() }
        } else {
            None
        };
        let data = row
            .filter(|p| p.exact_timeline <= 1 && p.reserved == [0; 2])
            .and_then(|p| {
                let (span, run, observed) = engine
                    .meter_session
                    .as_ref()?
                    .try_lock()
                    .ok()?
                    .current_time_run()?;
                // A seek can advance the RUN without changing epoch, rate
                // or generation. Do not refresh the previous run's summary.
                (span.epoch == p.epoch
                    && span.generation == p.generation
                    && span.sample_rate == p.rate
                    && span.channels == p.channels
                    && run == p.run
                    && observed
                        .checked_sub(p.last)
                        .is_some_and(|lag| lag <= u64::from(p.rate) * 2))
                .then_some(RunSummaryInput {
                    epoch: p.epoch,
                    generation: p.generation,
                    run: p.run,
                    first: p.first,
                    last: p.last,
                    observations: p.observations,
                    rate: p.rate,
                    channels: p.channels,
                    exact_timeline: p.exact_timeline == 1,
                    range: p.range,
                    maximum_true_peak: p.maximum_true_peak,
                    clip_events: p.clip_events,
                })
            });
        engine
            .watch_share
            .observe_run_summary(data, engine.meter_session.as_ref());
    }));
}

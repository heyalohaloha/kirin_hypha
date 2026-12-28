//! The sample rate of the stand-in DAW.
thread_local! {
    /// The rate of the stand-in DAW; only the answer sheets change it.
    pub(super) static DAW_RATE: std::cell::Cell<u32> = const { std::cell::Cell::new(48_000) };
}

pub(super) fn daw_rate() -> u32 {
    DAW_RATE.get()
}

/// The block limit of one take, which needs more blocks at a higher rate.
pub(super) fn blocks(at_48k: usize) -> usize {
    at_48k * daw_rate() as usize / 48_000
}

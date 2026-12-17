//! Borrowed message-thread ABI. Only validated, owned results leave this call.
#[path = "watch_reference_series_ffi.rs"]
mod series;
use crate::KirinHyphaEngine;
use kirin_measure::watch_link::{ReferenceMeterInput, ReferenceMeters};
use std::mem::{align_of, size_of};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::slice;

#[repr(C)]
pub struct KirinWatchReferenceMetersV1 {
    scope: u8,
    level: u8,
    side: u8,
    channels: u8,
    sample_rate_hz: u32,
    end_sample_exclusive: i64,
    lufs_s: f64,
    lufs_i: f64,
    true_peak: f64,
    psr: f64,
    crest: f64,
    vu_dbfs_300ms: [f64; 2],
    correlation: f64,
    balance_db: f64,
    balance_state: u8,
    field_observations: u8,
    field_density: *const u8,
    field_len: usize,
    mono_sum_db: [f64; 32],
    mono_sum_approximate_below_hz: f64,
    spectrum_scope: u8,
    spectrum_mode: u8,
    spectrum_primary_dbfs: *const f32,
    spectrum_side_dbfs: *const f32,
    spectrum_primary_count: usize,
    spectrum_side_count: usize,
}

fn aligned<T>(p: *const T) -> bool {
    !p.is_null() && (p as usize).is_multiple_of(align_of::<T>())
}

/// A non-empty extent must be the one agreed-size, readable C array.
unsafe fn fixed_slice<T>(
    p: *const T,
    count: usize,
    expected: usize,
    _owner: &KirinWatchReferenceMetersV1,
) -> Option<&[T]> {
    if count == 0 {
        return p.is_null().then_some(&[]);
    }
    (count == expected && aligned(p)).then(|| unsafe { slice::from_raw_parts(p, count) })
}

impl KirinWatchReferenceMetersV1 {
    /// Field/spectrum pointers are still borrowed from this one FFI call.
    unsafe fn checked(&self, revision: u64) -> Option<ReferenceMeters> {
        let field = unsafe { fixed_slice(self.field_density, self.field_len, 625, self) }?;
        let primary = unsafe {
            fixed_slice(
                self.spectrum_primary_dbfs,
                self.spectrum_primary_count,
                256,
                self,
            )
        }?;
        let side =
            unsafe { fixed_slice(self.spectrum_side_dbfs, self.spectrum_side_count, 256, self) }?;
        ReferenceMeters::new(
            revision,
            ReferenceMeterInput {
                scope: self.scope,
                level: self.level,
                side: self.side,
                channels: self.channels,
                sample_rate_hz: self.sample_rate_hz,
                end_sample_exclusive: self.end_sample_exclusive,
                lufs_s: self.lufs_s,
                lufs_i: self.lufs_i,
                true_peak: self.true_peak,
                psr: self.psr,
                crest: self.crest,
                vu: self.vu_dbfs_300ms,
                correlation: self.correlation,
                balance: self.balance_db,
                balance_state: self.balance_state,
                field_observations: self.field_observations,
                field,
                mono_sum: self.mono_sum_db,
                mono_below: self.mono_sum_approximate_below_hz,
                spectrum_scope: self.spectrum_scope,
                spectrum_mode: self.spectrum_mode,
                primary,
                side_spectrum: side,
            },
        )
    }
}

/// # Safety
/// The message-thread caller serializes the live engine with retirement.
/// Valid non-null payload and bounded arrays must be initialized, readable
/// for this call and disjoint from any mutable producer access.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_reference_meters(
    handle: *mut KirinHyphaEngine,
    revision: u64,
    payload: *const KirinWatchReferenceMetersV1,
    payload_bytes: usize,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !aligned(handle) {
            return 0;
        }
        let engine = unsafe { &*handle };
        let operation = catch_unwind(AssertUnwindSafe(|| {
            if revision == 0 && payload.is_null() && payload_bytes == 0 {
                return if engine.watch_share.set_reference_meters(None) {
                    2
                } else {
                    0
                };
            }
            let value =
                if aligned(payload) && payload_bytes == size_of::<KirinWatchReferenceMetersV1>() {
                    unsafe { (&*payload).checked(revision) }
                } else {
                    None
                };
            let valid = value.is_some();
            u8::from(engine.watch_share.set_reference_meters(value) && valid)
        }));
        operation.unwrap_or_else(|_| {
            engine.watch_share.set_reference_meters(None);
            0
        })
    }))
    .unwrap_or(0)
}

#[path = "watch_reference_state_ffi.rs"]
mod state;

#[path = "watch_reference_match_ffi.rs"]
mod match_receipt;

#[path = "watch_reference_version_state_ffi.rs"]
mod version_state;

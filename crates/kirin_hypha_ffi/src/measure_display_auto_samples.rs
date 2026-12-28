//! One written curve, for the tests that save and read an AUTO result.
use super::*;

pub(in super::super) unsafe fn sample_curve(
    owner: *mut KirinMeasureDisplayOwner,
    trial: u64,
) -> u8 {
    unsafe { sample_curve_at(owner, trial, 1.) }
}

pub(in super::super) unsafe fn sample_curve_at(
    owner: *mut KirinMeasureDisplayOwner,
    trial: u64,
    x: f64,
) -> u8 {
    let bins = [
        FileBin {
            x,
            value: [0., 4., 0., 0., 0.],
            mask: 34,
            reason: c"".as_ptr(),
        },
        FileBin {
            x: 2.,
            value: [0.; 5],
            mask: 0,
            reason: c"NO COHERENCE".as_ptr(),
        },
    ];
    let input = Series {
        run: 8,
        plan: 91,
        trial,
        ordinal: 2,
        axis: 5,
        reference: c"RAW".as_ptr(),
        band: c"SYNC".as_ptr(),
        unit: c"samples".as_ptr(),
        bins: bins.as_ptr(),
        count: 2,
        row: 0.,
        has_row: 0,
        aligned: 0,
        added: 0,
    };
    unsafe { kirin_hypha_auto_curve(owner, &input) }
}

//! Borrow only the exact bounded producer inputs; the Watch owns the result.
use super::{aligned, KirinHyphaEngine};
use kirin_measure::watch_link::{
    BalanceCurveInput, BalanceInput, BalanceLineInput, BalanceRowInput, BalanceShapeInput,
    ReferenceBalance, ReferenceVersionPart, VersionInput, VersionPairInput, VersionRange,
};
use std::mem::size_of;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::{slice, str};

unsafe fn array<T, Owner>(ptr: *const T, count: usize, max: usize, _owner: &Owner) -> Option<&[T]> {
    if count == 0 {
        return ptr.is_null().then_some(&[]);
    }
    (count <= max && aligned(ptr)).then(|| unsafe { slice::from_raw_parts(ptr, count) })
}

#[repr(C)]
struct Text {
    bytes: *const u8,
    len: usize,
}

impl Text {
    unsafe fn decode(&self, max: usize) -> Option<Option<String>> {
        let bytes = unsafe { array(self.bytes, self.len, max, self) }?;
        if bytes.is_empty() {
            return Some(None);
        }
        Some(Some(str::from_utf8(bytes).ok()?.to_owned()))
    }
}

#[repr(C)]
struct Curve {
    centers_hz: *const f64,
    median_dbfs: *const f32,
    count: usize,
}
impl Curve {
    unsafe fn decode(&self) -> Option<BalanceCurveInput> {
        Some(BalanceCurveInput {
            centers: unsafe { array(self.centers_hz, self.count, 64, self) }?.to_vec(),
            medians: unsafe { array(self.median_dbfs, self.count, 64, self) }?.to_vec(),
        })
    }
}

#[repr(C)]
struct Row {
    id: Text,
    name: Text,
    number: u8,
    is_target: u8,
    draw_gain_db: f64,
    curve: Curve,
}

#[repr(C)]
struct Line {
    id: Text,
    colour: u8,
}

#[repr(C)]
struct Shape {
    centers_hz: *const f64,
    mean_dbfs: *const f32,
    low_dbfs: *const f32,
    high_dbfs: *const f32,
    band_count: usize,
    count: u8,
    unmatched: u8,
}
impl Shape {
    unsafe fn decode(&self) -> Option<Option<BalanceShapeInput>> {
        let centers = unsafe { array(self.centers_hz, self.band_count, 64, self) }?;
        let mean = unsafe { array(self.mean_dbfs, self.band_count, 64, self) }?;
        let low = unsafe { array(self.low_dbfs, self.band_count, 64, self) }?;
        let high = unsafe { array(self.high_dbfs, self.band_count, 64, self) }?;
        if self.count == 0 {
            return (centers.is_empty() && self.unmatched == 0).then_some(None);
        }
        (self.unmatched <= 1).then(|| {
            Some(BalanceShapeInput {
                centers: centers.to_vec(),
                mean: mean.to_vec(),
                low: low.to_vec(),
                high: high.to_vec(),
                count: self.count,
                unmatched: self.unmatched == 1,
            })
        })
    }
}

#[repr(C)]
pub struct KirinWatchReferenceBalanceV1 {
    snapshot_revision: u64,
    all: u8,
    drawing: u8,
    a: Curve,
    rows: *const Row,
    row_count: usize,
    lines: *const Line,
    line_count: usize,
    shape: Shape,
}
impl KirinWatchReferenceBalanceV1 {
    unsafe fn decode(&self, revision: u64) -> Option<ReferenceBalance> {
        if self.all > 1 {
            return None;
        }
        let source_rows = unsafe { array(self.rows, self.row_count, 32, self) }?;
        let source_lines = unsafe { array(self.lines, self.line_count, 32, self) }?;
        let mut rows = Vec::with_capacity(source_rows.len());
        let mut lines = Vec::with_capacity(source_lines.len());
        for row in source_rows {
            if row.is_target > 1 {
                return None;
            }
            rows.push(BalanceRowInput {
                id: unsafe { row.id.decode(500) }??,
                name: unsafe { row.name.decode(96) }?,
                number: row.number,
                target: row.is_target == 1,
                curve: unsafe { row.curve.decode() }?,
                gain: row.draw_gain_db,
            });
        }
        for line in source_lines {
            lines.push(BalanceLineInput {
                id: unsafe { line.id.decode(500) }??,
                colour: line.colour,
            });
        }
        ReferenceBalance::new(
            revision,
            BalanceInput {
                snapshot_revision: self.snapshot_revision,
                all: self.all == 1,
                drawing: self.drawing,
                a: unsafe { self.a.decode() }?,
                rows,
                lines,
                shape: unsafe { self.shape.decode() }?,
            },
        )
    }
}

#[repr(C)]
struct Series {
    values: *const f32,
    count: usize,
}
#[repr(C)]
struct Centers {
    values: *const f64,
    count: usize,
}
#[repr(C)]
struct Range {
    begin: i64,
    end_exclusive: i64,
    rate_hz: u32,
    present: u8,
}
impl Range {
    fn decode(&self) -> Option<Option<VersionRange>> {
        match self.present {
            0 if self.begin == 0 && self.end_exclusive == 0 && self.rate_hz == 0 => Some(None),
            1 => Some(Some(VersionRange {
                start_sample: self.begin,
                end_sample_exclusive: self.end_exclusive,
                rate_hz: self.rate_hz,
            })),
            _ => None,
        }
    }
}
#[repr(C)]
struct Pair {
    a: Series,
    v: Series,
    a_p10: f64,
    a_median: f64,
    a_p90: f64,
    v_p10: f64,
    v_median: f64,
    v_p90: f64,
}
#[repr(C)]
pub struct KirinWatchReferenceVersionV1 {
    snapshot_revision: u64,
    alignment: u8,
    group: u8,
    channels: u8,
    level: u8,
    part: u32,
    parts: u32,
    offset: u32,
    total_count: u32,
    pair_range: Range,
    whole_selection: Range,
    source_total_frames: u64,
    source_rate_hz: u32,
    source_frames_per_bin: u32,
    pair_frames_per_tick: u32,
    centers: Centers,
    a_pass: *const u8,
    a_pass_count: usize,
    series: *const Pair,
    series_count: usize,
    v_gain_db: f64,
    a_balance_dbfs: [f64; 4],
    v_balance_dbfs: [f64; 4],
    a_blauert_db: f64,
    v_blauert_db: f64,
}
impl KirinWatchReferenceVersionV1 {
    unsafe fn decode(&self, revision: u64) -> Option<ReferenceVersionPart> {
        let pairs = unsafe { array(self.series, self.series_count, 4, self) }?;
        let mut series = Vec::with_capacity(pairs.len());
        for pair in pairs {
            series.push(VersionPairInput {
                a: unsafe { array(pair.a.values, pair.a.count, 192, self) }?.to_vec(),
                v: unsafe { array(pair.v.values, pair.v.count, 192, self) }?.to_vec(),
                a_stats: [pair.a_p10, pair.a_median, pair.a_p90],
                v_stats: [pair.v_p10, pair.v_median, pair.v_p90],
            });
        }
        ReferenceVersionPart::new(
            revision,
            VersionInput {
                snapshot_revision: self.snapshot_revision,
                alignment: self.alignment,
                group: self.group,
                channels: self.channels,
                level: self.level,
                part: self.part,
                parts: self.parts,
                offset: self.offset,
                total_count: self.total_count,
                pair_range: self.pair_range.decode()?,
                whole_selection: self.whole_selection.decode()?,
                source_total_frames: self.source_total_frames,
                source_rate_hz: self.source_rate_hz,
                source_frames_per_bin: self.source_frames_per_bin,
                pair_frames_per_tick: self.pair_frames_per_tick,
                centers: unsafe { array(self.centers.values, self.centers.count, 64, self) }?
                    .to_vec(),
                a_pass: unsafe { array(self.a_pass, self.a_pass_count, 192, self) }?.to_vec(),
                series,
                gain: self.v_gain_db,
                a_balance: self.a_balance_dbfs,
                v_balance: self.v_balance_dbfs,
                a_blauert: self.a_blauert_db,
                v_blauert: self.v_blauert_db,
            },
        )
    }
}

/// # Safety
/// The live engine and borrowed payload arrays are valid on the message thread
/// for this call only; they are readable, initialized and free of mutation.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_reference_balance(
    handle: *mut KirinHyphaEngine,
    revision: u64,
    payload: *const KirinWatchReferenceBalanceV1,
    payload_bytes: usize,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !aligned(handle) {
            return 0;
        }
        let engine = unsafe { &*handle };
        catch_unwind(AssertUnwindSafe(|| {
            if revision == 0 && payload.is_null() && payload_bytes == 0 {
                return if engine.watch_share.set_reference_balance(None) {
                    2
                } else {
                    0
                };
            }
            let value =
                if aligned(payload) && payload_bytes == size_of::<KirinWatchReferenceBalanceV1>() {
                    unsafe { (&*payload).decode(revision) }
                } else {
                    None
                };
            let valid = value.is_some();
            u8::from(engine.watch_share.set_reference_balance(value) && valid)
        }))
        .unwrap_or_else(|_| {
            engine.watch_share.set_reference_balance(None);
            0
        })
    }))
    .unwrap_or(0)
}

/// # Safety
/// The live engine and borrowed payload arrays are valid on the message thread
/// for this call only; they are readable, initialized and free of mutation.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_reference_version(
    handle: *mut KirinHyphaEngine,
    revision: u64,
    payload: *const KirinWatchReferenceVersionV1,
    payload_bytes: usize,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !aligned(handle) {
            return 0;
        }
        let engine = unsafe { &*handle };
        catch_unwind(AssertUnwindSafe(|| {
            if revision == 0 && payload.is_null() && payload_bytes == 0 {
                return if engine.watch_share.set_reference_version(None) {
                    2
                } else {
                    0
                };
            }
            let value =
                if aligned(payload) && payload_bytes == size_of::<KirinWatchReferenceVersionV1>() {
                    unsafe { (&*payload).decode(revision) }
                } else {
                    None
                };
            let valid = value.is_some();
            u8::from(engine.watch_share.set_reference_version(value) && valid)
        }))
        .unwrap_or_else(|_| {
            engine.watch_share.set_reference_version(None);
            0
        })
    }))
    .unwrap_or(0)
}

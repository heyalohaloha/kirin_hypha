//! POST, message thread only. The frozen AUTO journal is independent of the
//! current selection and the SOUND/SIGNAL export adapter. It owns no permits.
use super::KirinMeasureDisplayOwner;
use crate::measure_export_ffi::next_presentation_id;
use kirin_measure::{
    measure_auto_inventory::session::bundle::{
        file::{Bin, Curve, Journal, Part, Receipt},
        Export,
    },
    measure_presentation::MeasureState as State,
};
use std::{
    ffi::{c_char, c_void, CStr},
    panic::{catch_unwind, AssertUnwindSafe},
    time::{SystemTime, UNIX_EPOCH},
};

#[derive(Default)]
pub(super) struct AutoFile {
    run: u64,
    name: String,
    pub(super) time: u64,
    journal: Option<Journal>,
    curves: Vec<Curve>,
    added: Vec<Curve>, // the sweep's added frequencies, saved after every curve
    gathering: Option<u8>,
    pub(super) token: u64,
    pending: Option<(u64, Export)>,
}

impl AutoFile {
    fn accept(&mut self, part: Part, r: Receipt) -> Option<()> {
        if self.token != 0 || self.run == 0 || r.session != self.run {
            return None;
        }
        if self.journal.is_none() {
            self.journal = part.begin();
        }
        self.journal.as_mut()?.append(part, r)
    }
    fn encode_result(&self) -> Option<Export> {
        self.journal
            .as_ref()?
            .export_with_added(&self.name, self.time, &self.curves, &self.added)
    }
    pub(super) fn prepare(&mut self, id: &mut u64) -> u8 {
        let Some(data) = self.encode_result() else {
            return 3;
        };
        let Some(next) = next_presentation_id() else {
            return 3;
        };
        *id = next;
        self.pending = Some((next, data));
        1
    }
    pub(super) fn take(&mut self, id: u64) -> Option<Export> {
        if self.pending.as_ref()?.0 != id || id == 0 || self.token == 0 {
            return None;
        }
        self.pending.take().map(|v| v.1)
    }
}
fn with_owner<T: Default>(
    p: *mut KirinMeasureDisplayOwner,
    op: impl FnOnce(&mut AutoFile) -> Option<T>,
) -> T {
    catch_unwind(AssertUnwindSafe(|| {
        op(&mut unsafe { p.as_mut() }?.auto_file)
    }))
    .ok()
    .flatten()
    .unwrap_or_default()
}

// Pointers below are private to POST. All calls require its exclusively
// borrowed live display owner, NUL-terminated UTF8 literals or buffers, and
// prohibit re-entry. No call may originate on an audio thread.
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_begin(
    owner: *mut KirinMeasureDisplayOwner,
    run: u64,
    name: *const u8,
    len: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            *f = AutoFile::default();
            if run == 0 || name.is_null() || len > 1024 {
                return None;
            }
            let time = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .ok()?
                .as_millis()
                .try_into()
                .ok()?;
            let name = std::str::from_utf8(unsafe { std::slice::from_raw_parts(name, len) })
                .ok()?
                .to_owned();
            *f = AutoFile {
                time,
                name,
                run,
                ..Default::default()
            };
            Some(())
        });
    }));
}

#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_accept(
    owner: *mut KirinMeasureDisplayOwner,
    packet: *mut c_void,
    session: u64,
    ordinal: u32,
    stage: u64,
    plan: u64,
    epoch: u64,
    take: u64,
    finished: u32,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        if packet.is_null() {
            return 0;
        }
        // Ownership transfers even if the display owner has already disappeared.
        let (part, r) = *unsafe { Box::from_raw(packet.cast::<(Part, Receipt)>()) };
        with_owner(owner, |f| {
            if (
                r.session,
                r.ordinal,
                r.stage_run,
                r.plan_id,
                r.pair_epoch,
                r.last_take,
                u32::from(r.finished),
            ) != (session, ordinal, stage, plan, epoch, take, finished)
            {
                return None;
            }
            f.accept(part, r)?;
            Some(1)
        })
    }))
    .unwrap_or(0)
}

/// Why the partial list on screen stopped. Kept in the file; no permission.
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_end(
    owner: *mut KirinMeasureDisplayOwner,
    run: u64,
    code: *const c_char,
    item: u32,
    seconds: u32,
    widest_callback_ms: u32,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            if run == 0 || f.run != run {
                return None;
            }
            let code = unsafe { string(code) }?;
            let journal = f.journal.as_mut()?;
            Some(u8::from(journal.set_end(
                &code,
                item,
                seconds,
                widest_callback_ms,
            )))
        })
    }))
    .unwrap_or(0)
}

/// Whether this display's journal can continue the parked list. A continued run
/// is ahead of the parked copy, so asking accepts that; `reopen` (thawing the
/// sealed partial file so new items join it) needs both to end at the same item.
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_resume(
    owner: *mut KirinMeasureDisplayOwner,
    run: u64,
    passed: u32,
    reopen: u8,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            let held = f.journal.as_ref()?.passed();
            let passed = passed as usize;
            if run == 0
                || f.run != run
                || passed == 0
                || held < passed
                || (reopen != 0 && held != passed)
            {
                return None;
            }
            if reopen != 0 {
                f.token = 0;
                f.pending = None;
                f.curves.clear();
                f.added.clear();
                f.gathering = None;
            }
            Some(1)
        })
    }))
    .unwrap_or(0)
}

#[repr(C)]
struct FileBin {
    x: f64,
    value: [f64; 5],
    mask: u32,
    reason: *const c_char,
}
unsafe fn string(p: *const c_char) -> Option<String> {
    if p.is_null() {
        return None;
    }
    let s = unsafe { CStr::from_ptr(p) }.to_str().ok()?;
    (s.len() <= 512).then(|| s.to_owned())
}
include!("measure_display_auto_bin.rs");
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_curves_begin(
    owner: *mut KirinMeasureDisplayOwner,
    run: u64,
    stopped: u8,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            if stopped > 1 || f.token != 0 || !f.journal.as_ref()?.can_present(run, stopped == 1) {
                return None;
            }
            f.curves.clear();
            f.added.clear();
            f.gathering = Some(stopped);
            Some(1)
        })
    }))
    .unwrap_or(0)
}
#[repr(C)]
pub(super) struct Series {
    run: u64,
    plan: u64,
    trial: u64,
    ordinal: u32,
    axis: u32,
    reference: *const c_char,
    band: *const c_char,
    unit: *const c_char,
    bins: *const FileBin,
    count: usize,
    row: f64,
    has_row: u32,
    aligned: u32,
    added: u32,
}
/// The added frequencies of the line saved just before them: the same names as
/// that line, or nothing. A list with no reading at all is left out.
fn push_added(added: &mut Vec<Curve>, line: &Curve, mut curve: Curve) -> Option<()> {
    if (line.ordinal, line.plan_id, line.trial) != (curve.ordinal, curve.plan_id, curve.trial)
        || (&line.reference, &line.band, &line.unit) != (&curve.reference, &curve.band, &curve.unit)
        || (line.axis, line.basis, line.row) != (curve.axis, curve.basis, curve.row)
    {
        return None;
    }
    curve.delta_unit.clone_from(&line.delta_unit);
    let read = curve.bins.iter().any(|b| {
        [b.pre, b.post, b.delta, b.low, b.high]
            .iter()
            .any(Option::is_some)
    });
    if read {
        added.push(curve);
    }
    Some(())
}
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_curve(
    owner: *mut KirinMeasureDisplayOwner,
    raw: *const Series,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            // A rejected row voids this series batch. Restart rather than seal a prefix.
            let phase = f.gathering.take()?;
            let c = unsafe { raw.as_ref() }?;
            if f.token != 0
                || f.run != c.run
                || !f.journal.as_ref()?.owns_curve(c.ordinal, c.plan, c.trial)
                || c.bins.is_null()
                || !(1..=16384).contains(&c.count)
                || f.curves.len() + f.added.len() >= 16384
                || c.added > 1
                || c.aligned > 1
                || c.has_row > 1
                || !c.row.is_finite()
            {
                return None;
            }
            let bins = unsafe { std::slice::from_raw_parts(c.bins, c.count) }
                .iter()
                .map(|b| unsafe { b.copy() })
                .collect::<Option<Vec<_>>>()?;
            let reference = unsafe { string(c.reference) }?;
            let band = unsafe { string(c.band) }?;
            let unit = unsafe { string(c.unit) }?;
            if unit.is_empty() || !unit.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'%') {
                return None;
            }
            let axis = *["Hz", "ms", "dBFS", "sample", "block", "index"].get(c.axis as usize)?;
            let curve = Curve {
                ordinal: c.ordinal,
                plan_id: c.plan,
                trial: c.trial,
                reference,
                band,
                delta_unit: bins
                    .iter()
                    .any(|b| b.delta.is_some())
                    .then(|| match unit.as_str() {
                        "LUFS" => "LU".to_owned(),
                        "dBFS" | "dBTP" => "dB".to_owned(),
                        _ => unit.clone(),
                    }),
                unit,
                bins,
                axis,
                basis: if c.aligned == 1 { "aligned" } else { "raw" },
                row: (c.has_row != 0).then_some(c.row),
            };
            if c.added == 1 {
                push_added(&mut f.added, f.curves.last()?, curve)?;
            } else {
                f.curves.push(curve);
            }
            f.gathering = Some(phase);
            Some(1)
        })
    }))
    .unwrap_or(0)
}
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_matches(
    owner: *mut KirinMeasureDisplayOwner,
    token: u64,
    run: u64,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            Some(u8::from(token != 0 && token == f.token && run == f.run))
        })
    }))
    .unwrap_or(0)
}

#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_auto_seal(
    owner: *mut KirinMeasureDisplayOwner,
    run: u64,
    stopped: u8,
) -> u64 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            if stopped > 1 || f.token != 0 || !f.journal.as_ref()?.can_present(run, stopped == 1) {
                return None;
            }
            if f.gathering.take() != Some(stopped) {
                return None;
            }
            f.token = next_presentation_id()?;
            Some(f.token)
        })
    }))
    .unwrap_or(0)
}
type Writer = unsafe extern "C" fn(*mut c_void, *const u8, usize, *const u8, usize) -> u8;

/// Copy the already-sealed ordinary result bytes for local recovery.
/// This does not use or replace the one-shot explicit Save request.
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_measure_auto_copy_for_backup(
    owner: *mut KirinMeasureDisplayOwner,
    token: u64,
    run: u64,
    copy: Option<Writer>,
    ctx: *mut c_void,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            if token == 0 || f.token != token || f.run != run {
                return None;
            }
            let data = f.encode_result()?;
            Some(unsafe {
                copy?(
                    ctx,
                    data.json.as_ptr(),
                    data.json.len(),
                    data.csv.as_ptr(),
                    data.csv.len(),
                )
            })
        })
    }))
    .unwrap_or(0)
}
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_measure_auto_write(
    owner: *mut KirinMeasureDisplayOwner,
    id: u64,
    callback: Option<Writer>,
    ctx: *mut c_void,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        with_owner(owner, |f| {
            let data = f.take(id)?;
            let rc = unsafe {
                callback?(
                    ctx,
                    data.json.as_ptr(),
                    data.json.len(),
                    data.csv.as_ptr(),
                    data.csv.len(),
                )
            };
            // Match the C write-result codes. A callback's generic failure is not a stale request.
            Some(match rc {
                1 => 1, // both written
                3 => 3, // JSON written, CSV not written
                _ => 2, // neither written
            })
        })
    }))
    .unwrap_or(0)
}

#[cfg(test)]
#[path = "measure_display_auto_samples.rs"]
mod samples;
#[cfg(test)]
pub(super) use samples::{sample_curve, sample_curve_at};
#[cfg(test)]
#[path = "measure_pink_range_file_tests.rs"]
mod pink_range_file_tests;
#[cfg(test)]
#[path = "measure_display_auto_bin_tests.rs"]
mod proof_tests;
#[cfg(test)]
#[path = "measure_auto_tail_file_tests.rs"]
mod tail_file_tests;

#[cfg(test)]
#[path = "measure_display_auto_file_added_tests.rs"]
mod added_tests;

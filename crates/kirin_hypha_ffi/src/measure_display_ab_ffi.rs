//! Read-only RESPONSE projection and a one-shot pin for the displayed ticket.
use super::{AbOverlayRowError, MeasurePlotAxis, MeasurePlotGeometry, Slot, SlotError};
#[path = "measure_display_ab_compact.rs"]
mod compact;
#[path = "measure_display_harmonics.rs"]
mod harmonics;
use crate::measure_display_ffi::{KirinMeasureDisplayOwner, MeasureDisplayFrame};
use crate::measure_export_ffi::next_measure_token;
use compact::write_curve;
use harmonics::{measured_harmonics, KirinMeasureHarmonicSeries};
use kirin_measure::measure_ab_slots::MAX_SLOT_LABEL_CHARS;
use kirin_measure::measure_probe_signal::RESPONSE_FRAMES;
use kirin_measure::measure_result_owner::adapter::RunState;
use std::sync::atomic::AtomicU64;

const MAX_POINTS: usize = 512;
// The canonical sweep has 65,537 independent bins including DC and Nyquist.
// The ABI budget limits a drawing, not the accepted measurement document.
const MAX_RAW_GRID: usize = RESPONSE_FRAMES as usize / 2 + 1;
const LABEL_BYTES: usize = MAX_SLOT_LABEL_CHARS * 4; // 128 Unicode scalars, up to four bytes each
const KEY: &str = "response";
const AXIS: MeasurePlotAxis = MeasurePlotAxis::ResponseDifference;
const HARMONICS: &str = "harmonics";
const HARMONIC_AXIS: MeasurePlotAxis = MeasurePlotAxis::HarmonicRelativeLevel;
const NONE: u8 = 0;
const READY: u8 = 1;
const MISSING_A: u8 = 2;
const MISSING_B: u8 = 3;
const DIFFERENT_PLAN: u8 = 4;
const NO_CURVE: u8 = 5;
const TOO_MANY: u8 = 6;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct KirinMeasureAbPoint {
    hz: f64,
    db: f64,
    /// The original grid may contain unavailable positions between valid markers.
    join_previous: u32,
}

#[repr(C)]
pub struct KirinMeasureAbView {
    a_count: u32,
    b_count: u32,
    current_count: u32,
    a_label_len: u32,
    b_label_len: u32,
    a_label: [u8; LABEL_BYTES],
    b_label: [u8; LABEL_BYTES],
    current: [KirinMeasureAbPoint; MAX_POINTS],
    a: [KirinMeasureAbPoint; MAX_POINTS],
    b: [KirinMeasureAbPoint; MAX_POINTS],
    current_harmonics: KirinMeasureHarmonicSeries,
    a_harmonics: KirinMeasureHarmonicSeries,
    b_harmonics: KirinMeasureHarmonicSeries,
}

impl KirinMeasureDisplayOwner {
    fn accepted_response(&self) -> Option<(MeasureDisplayFrame, MeasurePlotGeometry)> {
        self.adapter.current_result().filter(|r| {
            let document = r.document();
            document.source == kirin_measure::measure_export::Source::Signal
                && document.plan.signal.is_some()
        })?;
        let RunState::Ready(ticket) = self.display_state() else {
            return None;
        };
        let frame = self
            .copy_selected_frame(ticket, &[KEY], MAX_RAW_GRID)
            .ok()??;
        let geometry = self
            .current_plot_geometry(&frame, Some(KEY), AXIS)
            .filter(|g| !g.points.is_empty() && g.evidence_points.is_empty())?;
        Some((frame, geometry))
    }

    fn drawable_response_frame(&self) -> Option<MeasureDisplayFrame> {
        let (frame, geometry) = self.accepted_response()?;
        // The raw grid can be valid yet impossible to represent in the
        // bounded display without bridging gaps. Such a curve is not shown,
        // so a token may instead represent the genuinely shown harmonics.
        let mut projected = [KirinMeasureAbPoint::default(); MAX_POINTS];
        write_curve(&geometry, &mut projected)
            .filter(|&count| count != 0)
            .map(|_| frame)
    }

    fn accepted_harmonics(&self) -> Option<(MeasureDisplayFrame, KirinMeasureHarmonicSeries)> {
        let (_, series) = measured_harmonics(self.adapter.current_result()?.document())?;
        let RunState::Ready(ticket) = self.display_state() else {
            return None;
        };
        let frame = self
            .copy_selected_frame(ticket, &[HARMONICS], MAX_RAW_GRID)
            .ok()??;
        self.current_plot_geometry(&frame, Some(HARMONICS), HARMONIC_AXIS)
            .filter(|geometry| !geometry.points.is_empty())?;
        Some((frame, series))
    }

    fn current_response_token(&mut self) -> u64 {
        let RunState::Ready(ticket) = self.display_state() else {
            self.ab_slots.presented_response = None;
            return 0;
        };
        if let Some((old, token)) = self.ab_slots.presented_response {
            if old == ticket {
                return token;
            }
        }
        self.ab_slots.presented_response = None;
        if self.drawable_response_frame().is_none() && self.accepted_harmonics().is_none() {
            // An accepted document is immutable for this ticket. Do not
            // rebuild a large rejected or absent RESPONSE every editor tick.
            self.ab_slots.presented_response = Some((ticket, 0));
            return 0;
        }
        static LAST_TOKEN: AtomicU64 = AtomicU64::new(0);
        let Some(token) = next_measure_token(&LAST_TOKEN) else {
            return 0;
        };
        self.ab_slots.presented_response = Some((ticket, token));
        token
    }

    fn set_presented_response(&mut self, slot: Slot, token: u64) -> bool {
        if token == 0 {
            return false;
        }
        let Some((ticket, current_token)) = self.ab_slots.presented_response else {
            return false;
        };
        if current_token != token || self.display_state() != RunState::Ready(ticket) {
            return false;
        }
        let pinned = if let Some(frame) = self.drawable_response_frame() {
            self.pin_accepted_measure(slot, &frame, KEY, AXIS)
        } else if let Some((frame, _)) = self.accepted_harmonics() {
            self.pin_accepted_measure(slot, &frame, HARMONICS, HARMONIC_AXIS)
        } else {
            return false;
        };
        if pinned.is_err() {
            return false;
        }
        // A click on a different row or a later result needs a freshly presented token.
        self.ab_slots.presented_response = None;
        true
    }

    fn response_overlay(&self, out: &mut KirinMeasureAbView) -> u8 {
        // Share the harmonic token's acceptance predicate. A valid result
        // wholly outside the displayed frequency range also has token zero;
        // never attach those samples to a cached undisplayed state.
        if let Some((_, series)) = self.accepted_harmonics() {
            out.current_harmonics = series;
        }
        out.a_label_len = 0;
        out.b_label_len = 0;
        if let Ok((a, b)) = self.ab_overlay() {
            out.a_label_len = write_label(a.chain(), &mut out.a_label);
            out.b_label_len = write_label(b.chain(), &mut out.b_label);
            if let (Some((a_basis, a)), Some((b_basis, b))) = (
                measured_harmonics(a.document()),
                measured_harmonics(b.document()),
            ) {
                if a_basis == b_basis {
                    out.a_harmonics = a;
                    out.b_harmonics = b;
                }
            }
        }
        out.a_count = 0;
        out.b_count = 0;
        out.current_count = self
            .accepted_response()
            .and_then(|(_, curve)| write_curve(&curve, &mut out.current))
            .unwrap_or(0) as u32;
        let [a, b] = match self.ab_overlay_row(KEY, AXIS, MAX_RAW_GRID * 2) {
            Ok(curves) => curves,
            Err(AbOverlayRowError::Selection(SlotError::MissingA)) => return MISSING_A,
            Err(AbOverlayRowError::Selection(SlotError::MissingB)) => return MISSING_B,
            Err(AbOverlayRowError::Selection(SlotError::DifferentPlan)) => return DIFFERENT_PLAN,
            Err(AbOverlayRowError::TooManyPoints) => return TOO_MANY,
            Err(_) => return NO_CURVE,
        };
        if a.points.len() > MAX_RAW_GRID || b.points.len() > MAX_RAW_GRID {
            return TOO_MANY;
        }
        // This compact first projection supports only measured ordinary RESPONSE data.
        // Never represent an envelope/history/censored state by a single dB number.
        if a.points.is_empty()
            || b.points.is_empty()
            || !a.evidence_points.is_empty()
            || !b.evidence_points.is_empty()
        {
            return NO_CURVE;
        }
        let (Some(a_count), Some(b_count)) =
            (write_curve(&a, &mut out.a), write_curve(&b, &mut out.b))
        else {
            return TOO_MANY;
        };
        out.a_count = a_count as u32;
        out.b_count = b_count as u32;
        READY
    }
}

fn write_label(text: &str, out: &mut [u8; LABEL_BYTES]) -> u32 {
    out.fill(0);
    let mut size = 0;
    for ch in text.chars() {
        let ch = if ch.is_control() { ' ' } else { ch };
        let mut buffer = [0; 4];
        let bytes = ch.encode_utf8(&mut buffer).as_bytes();
        let end = size + bytes.len();
        let Some(dst) = out.get_mut(size..end) else {
            break;
        };
        dst.copy_from_slice(bytes);
        size = end;
    }
    size as u32
}

/// # Safety
/// The live POST owner is accessed exclusively on the message thread. Query this
/// only for the presented SIGNAL view, and never to start a measurement.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_ab_response_token(
    owner: *mut KirinMeasureDisplayOwner,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { owner.as_mut() }.map_or(0, KirinMeasureDisplayOwner::current_response_token)
    }))
    .unwrap_or(0)
}

/// # Safety
/// The live POST owner is accessed exclusively on the message thread. Call only
/// for a direct user's click, with the exact previously presented token.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_ab_pin_response(
    owner: *mut KirinMeasureDisplayOwner,
    token: u64,
    slot: u8,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let slot = match slot {
            1 => Slot::A,
            2 => Slot::B,
            _ => return NONE,
        };
        let Some(owner) = (unsafe { owner.as_mut() }) else {
            return NONE;
        };
        u8::from(owner.set_presented_response(slot, token))
    }))
    .unwrap_or(0)
}

/// # Safety
/// Both pointers must be valid and non-aliased on the message thread. Non-null
/// out must point to an initialized view matching the supplied ABI size.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_ab_response_view(
    owner: *const KirinMeasureDisplayOwner,
    out_size: usize,
    out: *mut KirinMeasureAbView,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if out_size != std::mem::size_of::<KirinMeasureAbView>() {
            return NONE;
        }
        let Some(out) = (unsafe { out.as_mut() }) else {
            return NONE;
        };
        out.a_count = 0;
        out.b_count = 0;
        out.current_count = 0;
        out.a_label_len = 0;
        out.b_label_len = 0;
        out.current_harmonics = KirinMeasureHarmonicSeries::default();
        out.a_harmonics = KirinMeasureHarmonicSeries::default();
        out.b_harmonics = KirinMeasureHarmonicSeries::default();
        unsafe { owner.as_ref() }.map_or(NONE, |p| p.response_overlay(out))
    }))
    .unwrap_or(0)
}

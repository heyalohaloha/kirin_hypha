//! Read-only RESPONSE projection and a one-shot pin for the displayed ticket.
use super::{AbOverlayRowError, MeasurePlotAxis, MeasurePlotGeometry, Slot, SlotError};
use crate::measure_display_ffi::{KirinMeasureDisplayOwner, MeasureDisplayFrame};
use kirin_measure::measure_result_owner::adapter::RunState;
use std::sync::atomic::{AtomicU64, Ordering};

const MAX_POINTS: usize = 512;
const LABEL_BYTES: usize = 512; // 128 Unicode scalars, up to four bytes each
const KEY: &str = "response";
const AXIS: MeasurePlotAxis = MeasurePlotAxis::ResponseDifference;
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
}

impl KirinMeasureDisplayOwner {
    fn accepted_response_frame(&self) -> Option<MeasureDisplayFrame> {
        self.adapter.current_result().filter(|r| {
            let document = r.document();
            document.source == kirin_measure::measure_export::Source::Signal
                && document.plan.signal.is_some()
        })?;
        let RunState::Ready(ticket) = self.display_state() else {
            return None;
        };
        let frame = self
            .copy_selected_frame(ticket, &[KEY], MAX_POINTS)
            .ok()??;
        self.current_plot_geometry(&frame, Some(KEY), AXIS)
            .filter(|g| !g.points.is_empty() && g.evidence_points.is_empty())?;
        Some(frame)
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
        if self.accepted_response_frame().is_none() {
            return 0;
        }
        static LAST_TOKEN: AtomicU64 = AtomicU64::new(0);
        let Ok(previous) = LAST_TOKEN.fetch_update(Ordering::Relaxed, Ordering::Relaxed, |token| {
            token.checked_add(1)
        }) else {
            return 0;
        };
        let token = previous + 1;
        self.ab_slots.presented_response = Some((ticket, token));
        token
    }

    fn set_presented_response(&mut self, slot: Slot, token: u64) -> bool {
        let Some((ticket, current_token)) = self.ab_slots.presented_response else {
            return false;
        };
        if current_token != token || self.display_state() != RunState::Ready(ticket) {
            return false;
        }
        let Some(frame) = self.accepted_response_frame() else {
            return false;
        };
        if self.pin_accepted_measure(slot, &frame, KEY, AXIS).is_err() {
            return false;
        }
        // A click on a different row or a later result needs a freshly presented token.
        self.ab_slots.presented_response = None;
        true
    }

    fn response_overlay(&self, out: &mut KirinMeasureAbView) -> u8 {
        out.a_count = 0;
        out.b_count = 0;
        out.current_count = self
            .accepted_response_frame()
            .and_then(|frame| self.current_plot_geometry(&frame, Some(KEY), AXIS))
            .map_or(0, |curve| write_curve(&curve, &mut out.current) as u32);
        out.a_label_len = 0;
        out.b_label_len = 0;
        let [a, b] = match self.ab_overlay_row(KEY, AXIS, MAX_POINTS * 2) {
            Ok(curves) => curves,
            Err(AbOverlayRowError::Selection(SlotError::MissingA)) => return MISSING_A,
            Err(AbOverlayRowError::Selection(SlotError::MissingB)) => return MISSING_B,
            Err(AbOverlayRowError::Selection(SlotError::DifferentPlan)) => return DIFFERENT_PLAN,
            Err(AbOverlayRowError::TooManyPoints) => return TOO_MANY,
            Err(_) => return NO_CURVE,
        };
        if a.points.len() > MAX_POINTS || b.points.len() > MAX_POINTS {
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
        // Only label the exact two accepted curves drawn by this same view.
        let Ok((a_slot, b_slot)) = self.ab_overlay() else {
            return NO_CURVE;
        };
        out.a_label_len = write_label(a_slot.chain(), &mut out.a_label);
        out.b_label_len = write_label(b_slot.chain(), &mut out.b_label);
        out.a_count = write_curve(&a, &mut out.a) as u32;
        out.b_count = write_curve(&b, &mut out.b) as u32;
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

fn write_curve(curve: &MeasurePlotGeometry, out: &mut [KirinMeasureAbPoint; MAX_POINTS]) -> usize {
    let mut segments = curve.ordinary.iter().peekable();
    let mut previous = None;
    for (target, &(hz, db)) in out.iter_mut().zip(&curve.points) {
        while segments.peek().is_some_and(|s| s[1].0 < hz) {
            segments.next();
        }
        let current = (hz, db);
        let join_previous =
            previous.is_some_and(|prior| segments.peek().is_some_and(|s| **s == [prior, current]));
        *target = KirinMeasureAbPoint {
            hz,
            db,
            join_previous: u32::from(join_previous),
        };
        previous = Some(current);
    }
    curve.points.len()
}

/// # Safety
/// The live POST owner is accessed exclusively on the message thread. Query this
/// only for the presented SIGNAL RESPONSE row, and never to start a measurement.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_ab_response_token(
    owner: *mut KirinMeasureDisplayOwner,
) -> u64 {
    unsafe { owner.as_mut() }.map_or(0, KirinMeasureDisplayOwner::current_response_token)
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
    let slot = match slot {
        1 => Slot::A,
        2 => Slot::B,
        _ => return NONE,
    };
    let Some(owner) = (unsafe { owner.as_mut() }) else {
        return NONE;
    };
    u8::from(owner.set_presented_response(slot, token))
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
    unsafe { owner.as_ref() }.map_or(NONE, |p| p.response_overlay(out))
}

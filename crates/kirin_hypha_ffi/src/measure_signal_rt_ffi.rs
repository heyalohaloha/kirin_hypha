//! Narrow C ABI. Raw callback values cannot create a port or host admission.
use super::{
    post::{
        apply_post_block, end_post, invalidate_post_block, post_release_only, PreparedSignalPost,
    },
    pre::{apply_pre_block, invalidate_pre_block, PreparedSignalPre},
    SignalAudioPort,
};
use crate::measure_display_ffi::post_capture::PostObservedBlock;
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ProbeCallbackFormat, ProbePrecision, QualifiedProbeFormat},
        BlockEvidence, HostFormat, ProbeOutputSample, ProbeRenderClock, ProbeRunBinding, Route,
        Transport, Wrapper,
    },
    measure_probe_post_mute::PostMuteStatus,
    measure_probe_write::WriteResult,
    CaptureClockSource,
};
use std::{mem::size_of, num::NonZeroU64, slice};

pub struct KirinSignalPreRt(pub SignalAudioPort<PreparedSignalPre>);
pub struct KirinSignalPostRt {
    pub(crate) port: SignalAudioPort<PreparedSignalPost>,
    pub(crate) binding: ProbeRunBinding,
    /// The release word of the last block; serial callback only.
    pub(crate) released: u32,
}
/// Sole non-RT owner of the authenticated PRE receipt queue. This does not
/// arm, revoke, or release either callback.
///
/// # Safety
/// `owner` is null or a live trial owner that is not yet destroyed and that
/// no other thread borrows during this call (it is accessed as `&mut`).
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_native_pre_end(
    owner: *mut super::trial::KirinSignalTrialOwner,
    plan: u64,
    preparation: u64,
    pair: u64,
    run: u64,
    clock: u64,
    epoch: u64,
    end: i64,
) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(owner) = unsafe { owner.as_mut() } {
            owner.note_native_pre_end(plan, preparation, pair, run, clock, epoch, end);
        }
    }));
}

const PASSIVE: u8 = 0;
const WROTE_OR_MUTED: u8 = 1;
const TAIL_ACTIVE: u8 = 2;
const INVALID_BUFFER: u8 = 3;
const CAPTURED: u8 = 4;
const CONFIRMED_CLEAR: u8 = 8;

/// # Safety
/// Read only on the same serial PRE callback immediately after a real write.
/// Terminal blocks have returned their command already. This check never arms it.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_pre_rt_still_active(
    port: *const KirinSignalPreRt,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        u8::from(unsafe { port.as_ref() }.is_some_and(|port| port.0.current_is_allowed()))
    }))
    .unwrap_or(0)
}

#[repr(C)]
pub struct KirinSignalRtFacts {
    prepare_epoch: u64,
    route_plan: u64,
    route_prepare_epoch: u64,
    exact_pair: u64,
    callback_ns: u64,
    clock_id: u64,
    clock_epoch: u64,
    capture_offset: u64,
    render_position: i64,
    project_position: i64,
    rate_hz: u32,
    buffer_frames: u32,
    frames: u32,
    input_peak: f32,
    wrapper: u8,
    precision: u8,
    channels: u8,
    transport: u8,
    recording: u8,
    offline: u8,
    bypassed: u8,
    render_source: u8,
    position_valid: u8,
    peak_valid: u8,
    output_reserved: u8,
}

impl KirinSignalRtFacts {
    fn observed(&self) -> Option<ProbeCallbackFormat> {
        Some(ProbeCallbackFormat {
            prepare_epoch: NonZeroU64::new(self.prepare_epoch)?,
            format: QualifiedProbeFormat {
                wrapper: match self.wrapper {
                    1 => Wrapper::Au,
                    2 => Wrapper::Vst3,
                    3 => Wrapper::Aax,
                    _ => return None,
                },
                precision: match self.precision {
                    32 => ProbePrecision::Float,
                    64 => ProbePrecision::Double,
                    _ => return None,
                },
                rate_hz: self.rate_hz,
                buffer_frames: self.buffer_frames,
                callback_frames: self.frames,
                channels: self.channels,
            },
        })
    }
    fn route(&self) -> Option<Route> {
        NonZeroU64::new(self.route_plan)?;
        NonZeroU64::new(self.route_prepare_epoch)?;
        NonZeroU64::new(self.exact_pair)?;
        Some(Route {
            plan: self.route_plan,
            prepare_epoch: self.route_prepare_epoch,
            exact_pair: self.exact_pair,
        })
    }
    fn render(&self) -> Option<ProbeRenderClock> {
        let source = CaptureClockSource::from_probe_abi(self.render_source);
        if source == CaptureClockSource::StoppedPair
            && (!matches!(self.wrapper, 1 | 2)
                || self.position_valid != 1
                || self.transport != 1
                || self.recording != 1
                || self.offline != 1
                || self.bypassed != 1
                || self.output_reserved != 0
                || self.clock_epoch != self.route_prepare_epoch
                || self.route().is_none()
                || self.callback_time().is_none())
        {
            return None;
        }
        let clock = ProbeRenderClock {
            source,
            clock_id: self.clock_id,
            epoch: self.clock_epoch,
            position: self.render_position,
        };
        clock.end(self.frames)?;
        Some(clock)
    }
    fn callback_time(&self) -> Option<u64> {
        NonZeroU64::new(self.callback_ns).map(NonZeroU64::get)
    }
}

fn tri(value: u8) -> Option<bool> {
    match value {
        1 => Some(false),
        2 => Some(true),
        _ => None,
    }
}

fn addresses<Sample>(ptr: *const Sample, count: usize) -> Option<(usize, usize)> {
    if ptr.is_null() || !ptr.is_aligned() || !(1..=8192).contains(&count) {
        return None;
    }
    let start = ptr as usize;
    Some((
        start,
        start.checked_add(count.checked_mul(size_of::<Sample>())?)?,
    ))
}

fn overlaps(a: (usize, usize), b: (usize, usize)) -> bool {
    a.0 < b.1 && b.0 < a.1
}

// Safety: the caller owns initialized, writable, live buffers for the block.
unsafe fn outputs<'a, Sample: ProbeOutputSample>(
    first: *mut Sample,
    second: *mut Sample,
    frames: usize,
    channels: usize,
    independent_input: Option<(usize, usize)>,
) -> Option<[&'a mut [Sample]; 2]> {
    if !(1..=4096).contains(&frames) || !(1..=2).contains(&channels) {
        return None;
    }
    let a = addresses(first, frames)?;
    if independent_input.is_some_and(|input| overlaps(input, a)) {
        return None;
    }
    if channels == 1 {
        return Some([unsafe { slice::from_raw_parts_mut(first, frames) }, &mut []]);
    }
    let b = addresses(second, frames)?;
    if overlaps(a, b) || independent_input.is_some_and(|input| overlaps(input, b)) {
        return None;
    }
    Some(unsafe {
        [
            slice::from_raw_parts_mut(first, frames),
            slice::from_raw_parts_mut(second, frames),
        ]
    })
}

/// # Safety
/// One serial callback owns the live native port.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_pre_rt_invalidate(port: *mut KirinSignalPreRt) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(port) = unsafe { port.as_mut() } {
            invalidate_pre_block(&mut port.0);
        }
    }));
}

/// # Safety
/// One serial callback owns the live native port. This never grants unmute.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_post_rt_invalidate(port: *mut KirinSignalPostRt) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(port) = unsafe { port.as_mut() } {
            invalidate_post_block(&mut port.port);
        }
    }));
}

/// # Safety
/// The port and facts are live on the serial callback; output buffers are
/// valid and writable for the frame count. Frame receipt is null or live. Null port is passive.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_pre_rt_block(
    port: *mut KirinSignalPreRt,
    facts: *const KirinSignalRtFacts,
    first: *mut f32,
    second: *mut f32,
    written_frames: *mut u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        native_pre_block(
            port,
            facts,
            first,
            second,
            written_frames,
            ProbePrecision::Float,
        )
    }))
    .unwrap_or(3)
}

/// # Safety
/// The serial native double callback owns its actual outputs and live port.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_pre_rt_block_f64(
    port: *mut KirinSignalPreRt,
    facts: *const KirinSignalRtFacts,
    first: *mut f64,
    second: *mut f64,
    written_frames: *mut u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        native_pre_block(
            port,
            facts,
            first,
            second,
            written_frames,
            ProbePrecision::Double,
        )
    }))
    .unwrap_or(3)
}

unsafe fn native_pre_block<Sample: ProbeOutputSample + Into<f64>>(
    port: *mut KirinSignalPreRt,
    facts: *const KirinSignalRtFacts,
    first: *mut Sample,
    second: *mut Sample,
    written_frames: *mut u32,
    expected_precision: ProbePrecision,
) -> u8 {
    if let Some(output) = unsafe { written_frames.as_mut() } {
        *output = 0;
    }
    let Some(port) = (unsafe { port.as_mut() }) else {
        return PASSIVE;
    };
    let Some(facts) = (unsafe { facts.as_ref() }) else {
        invalidate_pre_block(&mut port.0);
        return INVALID_BUFFER;
    };
    if tri(facts.offline) == Some(true) {
        invalidate_pre_block(&mut port.0);
        return PASSIVE;
    }
    let Some(observed) = facts
        .observed()
        .filter(|observed| observed.format.precision == expected_precision)
    else {
        invalidate_pre_block(&mut port.0);
        return INVALID_BUFFER;
    };
    let channels = usize::from(facts.channels);
    let Some(mut out) = (unsafe { outputs(first, second, facts.frames as usize, channels, None) })
    else {
        invalidate_pre_block(&mut port.0);
        return INVALID_BUFFER;
    };
    let evidence = BlockEvidence {
        // Host identity was bound off RT. Never manufacture a host ID here.
        host: HostFormat {
            host_id: 0,
            host_version: 0,
            wrapper: observed.format.wrapper,
        },
        sample_rate: facts.rate_hz,
        frames: facts.frames,
        transport: match facts.transport {
            1 => Transport::Stopped,
            2 => Transport::Playing,
            _ => Transport::Unknown,
        },
        recording: tri(facts.recording),
        offline: tri(facts.offline),
        bypass: tri(facts.bypassed),
        position: (facts.position_valid == 1).then_some(facts.project_position),
        callback_ns: facts.callback_time(),
        input_peak: (facts.peak_valid == 1).then_some(facts.input_peak),
        route: facts.route(),
        post_muted: None, // Only the exact POST relay can supply it.
    };
    match apply_pre_block(
        &mut port.0,
        observed,
        evidence,
        facts.render(),
        facts.output_reserved != 0,
        &mut out[..channels],
    ) {
        WriteResult::PassThrough(_) => PASSIVE,
        WriteResult::Wrote { frames, .. } => {
            if let Some(output) = unsafe { written_frames.as_mut() } {
                *output = frames;
            }
            WROTE_OR_MUTED
        }
    }
}

/// # Safety
/// The port has one callback owner.
/// Original input and native outputs are valid, distinct actual buffers.
/// A malformed shape is a fault, never permission to release existing mute.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_post_rt_block(
    port: *mut KirinSignalPostRt,
    facts: *const KirinSignalRtFacts,
    original: *const f32,
    first: *mut f32,
    second: *mut f32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        native_post_block(port, facts, original, first, second, ProbePrecision::Float)
    }))
    .unwrap_or(3)
}

/// # Safety
/// The serial native double callback owns its actual outputs and live port.
/// The original is a separate f32 representation for analysis, not an
/// output buffer or an independent physical silence witness.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_post_rt_block_f64(
    port: *mut KirinSignalPostRt,
    facts: *const KirinSignalRtFacts,
    original: *const f32,
    first: *mut f64,
    second: *mut f64,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        native_post_block(port, facts, original, first, second, ProbePrecision::Double)
    }))
    .unwrap_or(3)
}

unsafe fn native_post_block<Sample: ProbeOutputSample>(
    port: *mut KirinSignalPostRt,
    facts: *const KirinSignalRtFacts,
    original: *const f32,
    first: *mut Sample,
    second: *mut Sample,
    expected_precision: ProbePrecision,
) -> u8 {
    let Some(port) = (unsafe { port.as_mut() }) else {
        return PASSIVE;
    };
    port.released = 0;
    let binding = port.binding;
    let Some(facts) = (unsafe { facts.as_ref() }) else {
        return reject_post(port);
    };
    if tri(facts.offline) == Some(true) {
        invalidate_post_block(&mut port.port);
        return PASSIVE;
    }
    let Some(observed) = facts
        .observed()
        .filter(|observed| observed.format.precision == expected_precision)
    else {
        return reject_post(port);
    };
    let channels = usize::from(facts.channels);
    let frames = facts.frames as usize;
    let Some(samples) = frames.checked_mul(channels) else {
        return reject_post(port);
    };
    let Some(original_range) = addresses(original, samples) else {
        return reject_post(port);
    };
    let Some(mut out) = (unsafe { outputs(first, second, frames, channels, Some(original_range)) })
    else {
        return reject_post(port);
    };
    let original = unsafe { slice::from_raw_parts(original, samples) };
    let release_only = (facts.transport == 2
        || (facts.transport == 1 && facts.position_valid != 1))
        && super::post::post_release_render_allowed(&mut port.port);

    let report = apply_post_block(
        &mut port.port,
        observed,
        PostObservedBlock {
            binding,
            first_frame: facts.capture_offset,
            sample_rate_hz: Some(facts.rate_hz),
            route: facts.route(),
            callback_ns: facts.callback_time(),
            clock: facts.render(),
            frames: facts.frames,
            channels,
            input: original,
        },
        facts.output_reserved != 0
            || (!release_only && (facts.transport != 1 || facts.position_valid != 1))
            || tri(facts.recording) != Some(false)
            || tri(facts.offline) != Some(false)
            || tri(facts.bypassed) != Some(false),
        facts.transport * u8::from(facts.transport == 2 || facts.position_valid == 1),
        &mut out[..channels],
    );
    port.released = report.release;
    let status = match report.status {
        PostMuteStatus::PassThrough => PASSIVE,
        PostMuteStatus::Muted => WROTE_OR_MUTED,
        PostMuteStatus::TailActive => TAIL_ACTIVE,
    };
    status
        | (if report.captured { CAPTURED } else { 0 })
        | (if report.confirmed_clear {
            CONFIRMED_CLEAR
        } else {
            0
        })
}

fn reject_post(port: &mut KirinSignalPostRt) -> u8 {
    invalidate_post_block(&mut port.port);
    INVALID_BUFFER
}

include!("measure_signal_rt_release_ffi.rs");

#[cfg(test)]
#[path = "measure_signal_rt_abi_contract_tests.rs"]
mod abi_contract_tests;
#[cfg(all(test, feature = "u07q"))]
#[path = "measure_u07q_tests.rs"]
mod u07q_tests;

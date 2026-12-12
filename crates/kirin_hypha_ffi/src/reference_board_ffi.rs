//! Worker-only ABI for the detached C/V measurement chain. No A or global publication.
use kirin_measure::channel_layout::ChannelLayout;
use kirin_measure::reference_board_chain::{BoardPush, ReferenceBoardChain};
use kirin_measure::reference_board_receipt::{
    BoardClock, BoardConfig, BoardIdentity, BoardInterval, ReferenceBoardRole, SampleRange,
};
use kirin_measure::spectrum::{SpectrumChannelMode, SpectrumScope};
use kirin_measure::CaptureClockSource;
use std::{mem::size_of, ptr, slice, thread};

#[path = "reference_board_ffi_read.rs"]
mod readout;
#[cfg(test)]
use readout::{kirin_hypha_ref_board_v1_read, Spectrum, Summary};

const ABI: u32 = 1;
const OK: i32 = 0;
const UNREADY: i32 = 1;
const STALE: i32 = 2;
const INVALID: i32 = -1;
const WRONG_ABI: i32 = -2;
const WRONG_THREAD: i32 = -3;
const MAX_SAMPLES: usize = 512;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Config {
    size: u32,
    version: u32,
    rate: u32,
    channels: u32,
    scope: u32,
    mode: u32,
    mask: u32,
    reserved: u32,
    generation: u64,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Interval {
    size: u32,
    version: u32,
    rate: u32,
    channels: u32,
    role: u32,
    clock_kind: u32,
    generation: u64,
    owner: u64,
    clock_id: u64,
    timeline_epoch: u64,
    selection: u64,
    mapping: u64,
    gain_epoch: u64,
    sequence: u64,
    host_start: i64,
    host_end: i64,
    source_start: i64,
    source_end: i64,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ReadRequest {
    size: u32,
    version: u32,
    kind: u32,
    out_bytes: u32,
    generation: u64,
    sequence: u64,
}

const _: [(); 40] = [(); size_of::<Config>()];
const _: [(); 120] = [(); size_of::<Interval>()];
const _: [(); 32] = [(); size_of::<ReadRequest>()];

pub struct Handle {
    owner_thread: thread::ThreadId,
    config: Config,
    chain: ReferenceBoardChain,
}

// The C owner must supply allocated, live, initialized input storage and valid,
// disjoint output storage. Reject null/misaligned storage; do not dereference an
// incompatible struct after reading its available two-u32 ABI prefix.
fn valid<T>(ptr: *const T) -> bool {
    !ptr.is_null() && ptr.is_aligned()
}

unsafe fn read_versioned<T: Copy>(p: *const T) -> Result<T, i32> {
    if !valid(p) {
        return Err(INVALID);
    }
    let header = p.cast::<u32>();
    if header.read() as usize != size_of::<T>() || header.add(1).read() != ABI {
        return Err(WRONG_ABI);
    }
    Ok(p.read())
}

impl Config {
    fn native(self) -> Option<BoardConfig> {
        if self.generation == 0
            || self.mask != 0xff
            || self.reserved != 0
            || !(8_000..=384_000).contains(&self.rate)
        {
            return None;
        }
        let layout = ChannelLayout::mono_or_stereo_by_count(self.channels as usize)?;
        let spectrum_scope = SpectrumScope::try_from(u8::try_from(self.scope).ok()?).ok()?;
        let spectrum_mode = SpectrumChannelMode::try_from(u8::try_from(self.mode).ok()?).ok()?;
        if self.channels == 1 && spectrum_mode != SpectrumChannelMode::Lr {
            return None;
        }
        Some(BoardConfig {
            sample_rate: self.rate,
            layout,
            spectrum_scope,
            spectrum_mode,
        })
    }
}

impl Interval {
    fn native(self, config: Config) -> Option<BoardInterval> {
        if self.rate != config.rate
            || self.channels != config.channels
            || self.generation != config.generation
            || self.sequence == 0
            || [
                self.owner,
                self.clock_id,
                self.timeline_epoch,
                self.selection,
                self.mapping,
                self.gain_epoch,
            ]
            .contains(&0)
        {
            return None;
        }
        let role = match self.role {
            1 => ReferenceBoardRole::C,
            2 => ReferenceBoardRole::V,
            _ => return None,
        };
        let kind = match self.clock_kind {
            1 => CaptureClockSource::ProjectTimeline,
            2 => CaptureClockSource::AudioRenderTimeline,
            _ => return None,
        };
        Some(BoardInterval {
            identity: BoardIdentity {
                clock: BoardClock {
                    owner: self.owner,
                    clock_id: self.clock_id,
                    timeline_epoch: self.timeline_epoch,
                    kind,
                },
                generation: self.generation,
                role,
                selection: self.selection,
                mapping: self.mapping,
                gain_epoch: self.gain_epoch,
            },
            sequence: self.sequence,
            sample_rate: self.rate,
            layout: ChannelLayout::mono_or_stereo_by_count(self.channels as usize)?,
            host: SampleRange {
                start: self.host_start,
                end: self.host_end,
            },
            mapped_source: SampleRange {
                start: self.source_start,
                end: self.source_end,
            },
        })
    }
}

impl Handle {
    fn on_owner(&self) -> bool {
        self.owner_thread == thread::current().id()
    }

    fn invalid(&mut self, why: i32) -> i32 {
        self.chain.reset();
        why
    }
}

/// # Safety
/// Non-null `config` must contain an initialized ABI header and, when valid,
/// a full configuration. `out` must be writable and disjoint from it.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_ref_board_v1_create(
    config: *const Config,
    out: *mut *mut Handle,
) -> i32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !valid(out) {
            return INVALID;
        }
        out.write(ptr::null_mut());
        let config = match read_versioned(config) {
            Ok(config) => config,
            Err(code) => return code,
        };
        let Some(native) = config.native() else {
            return INVALID;
        };
        let Ok(chain) = ReferenceBoardChain::new(native) else {
            return INVALID;
        };
        out.write(Box::into_raw(Box::new(Handle {
            owner_thread: thread::current().id(),
            config,
            chain,
        })));
        OK
    }))
    .unwrap_or(-1)
}

/// # Safety
/// `handle` must be live and exclusively owned by its creating worker. The
/// supplied interval and interleaved PCM must be readable and non-aliasing.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_ref_board_v1_push(
    handle: *mut Handle,
    pcm: *const f32,
    len: usize,
    interval: *const Interval,
) -> i32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !valid(handle) {
            return INVALID;
        }
        if !(*handle).on_owner() {
            return WRONG_THREAD;
        }
        let h = &mut *handle;
        let interval = match read_versioned(interval) {
            Ok(interval) => interval,
            Err(code) => return h.invalid(code),
        };
        let Some(native) = interval.native(h.config) else {
            return h.invalid(INVALID);
        };
        let frames = interval.host_end.checked_sub(interval.host_start);
        if !valid(pcm)
            || !(1..=MAX_SAMPLES).contains(&len)
            || !frames.is_some_and(|n| {
                (1..=256).contains(&n)
                    && Some(n) == interval.source_end.checked_sub(interval.source_start)
                    && n.checked_mul(i64::from(interval.channels)) == Some(len as i64)
            })
        {
            return h.invalid(INVALID);
        }
        let pcm = slice::from_raw_parts(pcm, len);
        if pcm.iter().any(|sample| !sample.is_finite()) {
            return h.invalid(INVALID);
        }
        match h.chain.push(native, pcm) {
            BoardPush::Accepted | BoardPush::Restarted => OK,
            BoardPush::Stale | BoardPush::Sealed => STALE,
            BoardPush::Invalid => h.invalid(INVALID),
        }
    }))
    .unwrap_or(-1)
}

/// # Safety
/// The creating worker must own the live `handle` exclusively. Non-null
/// `config` must be initialized and readable, disjoint from the handle.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_ref_board_v1_reset(
    handle: *mut Handle,
    config: *const Config,
    generation: u64,
) -> i32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !valid(handle) {
            return INVALID;
        }
        if !(*handle).on_owner() {
            return WRONG_THREAD;
        }
        let h = &mut *handle;
        let config = match read_versioned(config) {
            Ok(config) => config,
            Err(code) => return h.invalid(code),
        };
        let Some(native) = config.native() else {
            return h.invalid(INVALID);
        };
        if generation != config.generation || generation <= h.config.generation {
            return h.invalid(INVALID);
        }
        if h.chain.reconfigure(native).is_err() {
            return INVALID;
        }
        h.config = config;
        OK
    }))
    .unwrap_or(-1)
}

/// # Safety
/// Non-null `handle` must be live and not used concurrently. Release it at
/// most once, on the worker that created it.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_ref_board_v1_drop(handle: *mut Handle) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        // The owner must drop before terminating the worker. A different worker
        // cannot take ownership of or retire the handle.
        if valid(handle) && (*handle).on_owner() {
            drop(Box::from_raw(handle));
        }
    }));
}

#[cfg(test)]
#[path = "reference_board_ffi_tests.rs"]
mod tests;

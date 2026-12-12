//! Distinct bounded copies from the same generation and receipt.
use super::{
    read_versioned, valid, Config, Handle, ReadRequest, INVALID, OK, STALE, UNREADY, WRONG_THREAD,
};
use kirin_measure::reference_board_receipt::{
    BoardWindow, ReferenceBoardReceipt, ReferenceBoardRole,
};
use kirin_measure::spectrum::SPECTRUM_BAND_COUNT;
use kirin_measure::stereo_meter::{BalanceState, STEREO_FIELD_BINS};
use std::ffi::c_void;
use std::mem::size_of;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub(super) struct Window {
    pub(super) host_start: i64,
    pub(super) host_end: i64,
    pub(super) source_start: i64,
    pub(super) source_end: i64,
    pub(super) filter_origin_host: i64,
}

#[repr(C)]
#[derive(Default)]
pub(super) struct Summary {
    pub(super) identity: [u64; 8], // generation, owner, clock, timeline, selection, mapping, gain, sequence
    pub(super) observed_frames: u64,
    pub(super) format: [u32; 6], // rate, channels, role, clock_kind, scope, mode
    pub(super) valid_bits: u32,
    pub(super) scalar_bits: u32,
    pub(super) warm_cells: u32,
    pub(super) warm_flags: u32, // full spectral aperture, exact sealed cue
    pub(super) balance_state: u32,
    pub(super) reserved: u32,
    pub(super) windows: [Window; 9],
    pub(super) scalars: [f64; 11], // VU L/R, LUFS-S, TP, PSR, crest, LUFS-I, correlation, balance, MONO approx Hz, FFT energy
}

#[repr(C)]
pub(super) struct Spectrum {
    pub(super) bins: [f32; SPECTRUM_BAND_COUNT],
    pub(super) min_hz: f32,
    pub(super) max_hz: f32,
    pub(super) aperture: u32,
    pub(super) fft_size: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct Space {
    mono_mask: u32,
    density_valid: u32,
    mono: [f32; 32],
    density: [u8; STEREO_FIELD_BINS],
    reserved: [u8; 3],
}

const _: [(); 568] = [(); size_of::<Summary>()];
const _: [(); 1040] = [(); size_of::<Spectrum>()];
const _: [(); 764] = [(); size_of::<Space>()];

fn window(w: BoardWindow) -> Window {
    Window {
        host_start: w.host.start,
        host_end: w.host.end,
        source_start: w.mapped_source.start,
        source_end: w.mapped_source.end,
        filter_origin_host: w.filter_origin_host,
    }
}

fn summary(r: &ReferenceBoardReceipt, c: Config) -> Summary {
    let id = r.identity;
    let mut s = Summary {
        identity: [
            id.generation,
            id.clock.owner,
            id.clock.clock_id,
            id.clock.timeline_epoch,
            id.selection,
            id.mapping,
            id.gain_epoch,
            r.sequence,
        ],
        observed_frames: r.warmup.observed_frames,
        format: [
            c.rate,
            c.channels,
            match id.role {
                ReferenceBoardRole::C => 1,
                ReferenceBoardRole::V => 2,
            },
            id.clock.kind as u32,
            c.scope,
            c.mode,
        ],
        valid_bits: u32::from(r.valid_bits()),
        warm_cells: u32::from(r.warmup.exact_100ms_cells),
        warm_flags: u32::from(r.warmup.has_full_spectral_aperture)
            | (u32::from(r.warmup.cue_sealed_at_exact_end) << 1),
        ..Summary::default()
    };
    let mut scalar = |idx: usize, value: Option<f64>| {
        if let Some(value) = value.filter(|v| v.is_finite()) {
            s.scalars[idx] = value;
            s.scalar_bits |= 1 << idx;
        }
    };
    if let Some(fact) = &r.vu {
        s.windows[0] = window(fact.window);
        scalar(0, fact.value[0]);
        scalar(1, fact.value[1]);
    }
    for (slot, idx, entry) in [
        (1, 2, &r.lufs_s),
        (2, 3, &r.true_peak),
        (3, 4, &r.psr),
        (4, 5, &r.crest),
        (6, 6, &r.lufs_i),
    ] {
        if let Some(fact) = entry {
            s.windows[slot] = window(fact.window);
            scalar(idx, Some(fact.value));
        }
    }
    if let Some(fact) = &r.frequency {
        s.windows[5] = window(fact.window);
        scalar(10, Some(fact.value.windowed_energy));
    }
    if let Some(fact) = &r.space {
        s.windows[7] = window(fact.window);
        let v = &fact.value;
        scalar(7, v.correlation);
        scalar(8, v.balance_db);
        scalar(9, v.mono_sum_approximate_below_hz.map(f64::from));
        s.balance_state = match v.balance_state {
            BalanceState::Unavailable => 0,
            BalanceState::Numeric => 1,
            BalanceState::LeftOnly => 2,
            BalanceState::RightOnly => 3,
        };
        if let Some(m) = &v.mono_sum {
            s.windows[8] = window(m.window);
            s.valid_bits |= 1 << 8;
        }
    }
    s
}

/// # Safety
/// The creating worker must own the live handle. A non-null request is
/// initialized, and the corresponding output must be writable and disjoint.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_ref_board_v1_read(
    handle: *const Handle,
    request: *const ReadRequest,
    out: *mut c_void,
) -> i32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !valid(handle) {
            return INVALID;
        }
        let h = &*handle;
        if !h.on_owner() {
            return WRONG_THREAD;
        }
        let req = match read_versioned(request) {
            Ok(req) => req,
            Err(code) => return code,
        };
        // Initialize correctly shaped outputs even when missing; consumers still
        // must honor the return value and never reuse a previous receipt.
        macro_rules! output {
            ($ty:ty, $initial:expr) => {{
                let p = out.cast::<$ty>();
                if !valid(p) || req.out_bytes as usize != size_of::<$ty>() {
                    return INVALID;
                }
                p.write($initial);
                p
            }};
        }
        let result = || -> Result<ReferenceBoardReceipt, i32> {
            if req.generation == 0 || (req.kind != 0 && req.sequence == 0) {
                return Err(INVALID);
            }
            if req.generation != h.config.generation {
                return Err(STALE);
            }
            let receipt = h.chain.read().ok_or(UNREADY)?;
            if req.sequence != 0 && req.sequence != receipt.sequence {
                return Err(STALE);
            }
            Ok(receipt)
        };
        macro_rules! receipt {
            () => {
                match result() {
                    Ok(receipt) => receipt,
                    Err(code) => return code,
                }
            };
        }
        match req.kind {
            0 => {
                let p = output!(Summary, Summary::default());
                p.write(summary(&receipt!(), h.config));
            }
            1 => {
                let p = output!(
                    Spectrum,
                    Spectrum {
                        bins: [0.0; SPECTRUM_BAND_COUNT],
                        min_hz: 0.0,
                        max_hz: 0.0,
                        aperture: 0,
                        fft_size: 0
                    }
                );
                let Some(f) = receipt!().frequency else {
                    return UNREADY;
                };
                let v = f.value;
                p.write(Spectrum {
                    bins: v.dbfs,
                    min_hz: v.min_hz,
                    max_hz: v.max_hz,
                    aperture: v.aperture_samples,
                    fft_size: v.fft_size,
                });
            }
            2 => {
                let mut v = Space {
                    mono_mask: 0,
                    density_valid: 0,
                    mono: [0.0; 32],
                    density: [0; STEREO_FIELD_BINS],
                    reserved: [0; 3],
                };
                let p = output!(Space, v);
                let Some(f) = receipt!().space else {
                    return UNREADY;
                };
                if let Some(density) = f.value.density {
                    v.density = density;
                    v.density_valid = 1;
                }
                if let Some(mono) = f.value.mono_sum {
                    for (i, value) in mono.value.iter().enumerate() {
                        if let Some(value) = value.filter(|v| v.is_finite()) {
                            v.mono[i] = value;
                            v.mono_mask |= 1 << i;
                        }
                    }
                }
                if v.density_valid == 0 && v.mono_mask == 0 {
                    return UNREADY;
                }
                p.write(v);
            }
            _ => return INVALID,
        }
        OK
    }))
    .unwrap_or(-1)
}

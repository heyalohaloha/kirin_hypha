//! Same-candidate POST Spectrum ABI. The recovery batch carries already-computed facts only.

use super::{
    spectrum_status_to_abi, SpectrumViewSnapshot, SpectrumViewStatus, KIRIN_SPECTRUM_ACTIVE,
    KIRIN_SPECTRUM_CHANNEL_LR, KIRIN_SPECTRUM_HIDDEN,
};
use kirin_measure::{
    AnalysisViewMode, SpectrumFrame, SpectrumTimelineFrame, SPECTRUM_BAND_COUNT,
    SPECTRUM_DIFFERENCE_TIMELINE_CAPACITY,
};

/// UI-only; reports floor damping separately from a missing SHAPE value.
#[no_mangle]
pub extern "C" fn kirin_hypha_spectrum_band_trust(
    pre_dbfs: f32,
    post_dbfs: f32,
    shape: bool,
    shape_valid: bool,
) -> u8 {
    std::panic::catch_unwind(|| band_trust(pre_dbfs, post_dbfs, shape, shape_valid)).unwrap_or(0)
}

fn band_trust(pre_dbfs: f32, post_dbfs: f32, shape: bool, shape_valid: bool) -> u8 {
    use kirin_measure::spectrum::SPECTRUM_DISPLAY_FLOOR_END_DBFS;
    if !pre_dbfs.is_finite() || !post_dbfs.is_finite() || (shape && !shape_valid) {
        return 0;
    }
    let level = if shape {
        pre_dbfs.min(post_dbfs)
    } else {
        pre_dbfs.max(post_dbfs)
    };
    if level < SPECTRUM_DISPLAY_FLOOR_END_DBFS {
        1
    } else {
        2
    }
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct KirinSpectrumView {
    pub status: u8,
    pub has_data: u8,
    pub channel_mode: u8,
    pub channels: u8,
    pub sample_rate: u32,
    pub min_hz: f32,
    pub max_hz: f32,
    pub pre_dbfs: [f32; SPECTRUM_BAND_COUNT],
    pub post_dbfs: [f32; SPECTRUM_BAND_COUNT],
    pub display_db: [f32; SPECTRUM_BAND_COUNT],
    pub presentation_end_samples: i64,
    pub aperture_samples: u32,
    pub fft_size: u32,
    pub approximate_below_hz: f32,
    pub post_has_data: u8,
    pub post_reserved: [u8; 3],
    pub shape_has_energy: u8,
    pub analysis_view: u8,
    pub shape_reserved: [u8; 2],
    pub shape_energy_delta_db: f32,
    pub shape_db: [f32; SPECTRUM_BAND_COUNT],
    pub shape_valid: [u8; SPECTRUM_BAND_COUNT],
}

#[repr(C)]
pub struct KirinSpectrumBatch {
    pub latest: KirinSpectrumView,
    pub count: u32,
    pub reserved: u32,
    pub frames: [KirinSpectrumView; SPECTRUM_DIFFERENCE_TIMELINE_CAPACITY],
}

pub(super) fn c_spectrum_from_timeline(
    status: u8,
    difference: &SpectrumTimelineFrame,
) -> KirinSpectrumView {
    let shape =
        std::array::from_fn::<_, SPECTRUM_BAND_COUNT, _>(|index| difference.shape_db_at(index));
    KirinSpectrumView {
        status,
        has_data: 1,
        channel_mode: difference.channel_mode as u8,
        channels: difference.channels,
        sample_rate: difference.sample_rate,
        min_hz: difference.min_hz,
        max_hz: difference.max_hz,
        pre_dbfs: difference.pre_dbfs,
        post_dbfs: difference.post_dbfs,
        display_db: difference.display_db,
        presentation_end_samples: difference.presentation_end_samples,
        aperture_samples: difference.aperture_samples,
        fft_size: difference.fft_size,
        approximate_below_hz: difference.approximate_below_hz,
        post_has_data: 1,
        post_reserved: [0; 3],
        shape_has_energy: u8::from(difference.energy_delta_db.is_some()),
        analysis_view: difference.view,
        shape_reserved: [0; 2],
        shape_energy_delta_db: difference.energy_delta_db.unwrap_or(0.0),
        shape_db: shape.map(|value| value.unwrap_or(0.0)),
        shape_valid: shape.map(|value| u8::from(value.is_some())),
    }
}

pub(super) fn to_c_spectrum(snapshot: SpectrumViewSnapshot) -> KirinSpectrumView {
    to_c_spectrum_view(&snapshot)
}

fn to_c_spectrum_view(snapshot: &SpectrumViewSnapshot) -> KirinSpectrumView {
    let status = spectrum_status_to_abi(snapshot.status);
    if snapshot.analysis_mode == AnalysisViewMode::Spectrum {
        if let Some(difference) = snapshot.difference.as_ref() {
            return c_spectrum_from_difference(status, difference);
        }
        if let Some(post) = snapshot.post_spectrum.as_ref() {
            return c_spectrum_from_post(status, post);
        }
    }
    let mut empty = empty_c_spectrum();
    empty.status = status;
    empty.channel_mode = snapshot.channel_mode as u8;
    empty.channels = snapshot.channels;
    empty
}

fn c_spectrum_from_difference(
    status: u8,
    difference: &kirin_measure::SpectrumDifference,
) -> KirinSpectrumView {
    KirinSpectrumView {
        status,
        has_data: 1,
        channel_mode: difference.channel_mode as u8,
        channels: difference.channels,
        sample_rate: difference.sample_rate,
        min_hz: difference.min_hz,
        max_hz: difference.max_hz,
        pre_dbfs: difference.pre_dbfs,
        post_dbfs: difference.post_dbfs,
        display_db: difference.display_db,
        presentation_end_samples: difference.presentation_end_samples,
        aperture_samples: difference.aperture_samples,
        fft_size: difference.fft_size,
        approximate_below_hz: difference.approximate_below_hz,
        post_has_data: 1,
        post_reserved: [0; 3],
        shape_has_energy: u8::from(difference.energy_delta_db.is_some()),
        analysis_view: difference.view,
        shape_reserved: [0; 2],
        shape_energy_delta_db: difference.energy_delta_db.unwrap_or(0.0),
        shape_db: difference.shape_db,
        shape_valid: difference.shape_valid.map(u8::from),
    }
}

fn c_spectrum_from_post(status: u8, post: &SpectrumFrame) -> KirinSpectrumView {
    KirinSpectrumView {
        status,
        has_data: 0,
        channel_mode: post.channel_mode as u8,
        channels: post.channels,
        sample_rate: post.sample_rate,
        min_hz: post.min_hz,
        max_hz: post.max_hz,
        pre_dbfs: [0.0; SPECTRUM_BAND_COUNT],
        post_dbfs: post.dbfs,
        display_db: [0.0; SPECTRUM_BAND_COUNT],
        presentation_end_samples: post.presentation_end_samples,
        aperture_samples: post.aperture_samples,
        fft_size: post.fft_size,
        approximate_below_hz: 3.0 * post.sample_rate as f32 / post.aperture_samples as f32,
        post_has_data: 1,
        post_reserved: [0; 3],
        shape_has_energy: 0,
        analysis_view: post.view,
        shape_reserved: [0; 2],
        shape_energy_delta_db: 0.0,
        shape_db: [0.0; SPECTRUM_BAND_COUNT],
        shape_valid: [0; SPECTRUM_BAND_COUNT],
    }
}

pub(super) fn empty_c_spectrum() -> KirinSpectrumView {
    KirinSpectrumView {
        status: KIRIN_SPECTRUM_HIDDEN,
        has_data: 0,
        channel_mode: KIRIN_SPECTRUM_CHANNEL_LR,
        channels: 0,
        sample_rate: 0,
        min_hz: 0.0,
        max_hz: 0.0,
        pre_dbfs: [0.0; SPECTRUM_BAND_COUNT],
        post_dbfs: [0.0; SPECTRUM_BAND_COUNT],
        display_db: [0.0; SPECTRUM_BAND_COUNT],
        presentation_end_samples: 0,
        aperture_samples: 0,
        fft_size: 0,
        approximate_below_hz: 0.0,
        post_has_data: 0,
        post_reserved: [0; 3],
        shape_has_energy: 0,
        analysis_view: 0,
        shape_reserved: [0; 2],
        shape_energy_delta_db: 0.0,
        shape_db: [0.0; SPECTRUM_BAND_COUNT],
        shape_valid: [0; SPECTRUM_BAND_COUNT],
    }
}

pub(super) fn to_c_spectrum_batch(snapshot: SpectrumViewSnapshot) -> KirinSpectrumBatch {
    let latest = to_c_spectrum_view(&snapshot);
    let mut frames = [empty_c_spectrum(); SPECTRUM_DIFFERENCE_TIMELINE_CAPACITY];
    let mut count = 0usize;
    if snapshot.analysis_mode == AnalysisViewMode::Spectrum {
        if snapshot.status == SpectrumViewStatus::Active {
            for difference in snapshot.spectrum_timeline.frames() {
                frames[count] = c_spectrum_from_timeline(KIRIN_SPECTRUM_ACTIVE, difference);
                count += 1;
            }
        }
        if count == 0 {
            let status = spectrum_status_to_abi(snapshot.status);
            for post in snapshot.post_spectrum_history.frames() {
                frames[count] = c_spectrum_from_post(status, post);
                count += 1;
            }
        }
    }
    KirinSpectrumBatch {
        latest,
        count: count as u32,
        reserved: 0,
        frames,
    }
}

/// Poll presentation continuity together with the unchanged legacy recovery batch.
///
/// # Safety
/// All pointers must be live and writable as applicable. UI thread only.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_spectrum_batch_continuous(
    handle: *mut super::KirinHyphaEngine,
    out: *mut KirinSpectrumBatch,
    post_continuity: *mut u64,
    delta_continuity: *mut u64,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        poll_spectrum_batch(handle, out, post_continuity, delta_continuity, None)
    }))
    .unwrap_or(false)
}

/// Same UI poll with an explicit current Watch observation. A false flag
/// clears only the optional Watch extension. The C view ABI is unchanged.
///
/// # Safety
/// Same as kirin_hypha_poll_spectrum_batch_continuous.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_spectrum_batch_watch(
    handle: *mut super::KirinHyphaEngine,
    out: *mut KirinSpectrumBatch,
    post_continuity: *mut u64,
    delta_continuity: *mut u64,
    watch_current: bool,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        poll_spectrum_batch(
            handle,
            out,
            post_continuity,
            delta_continuity,
            Some(watch_current),
        )
    }))
    .unwrap_or(false)
}

unsafe fn poll_spectrum_batch(
    handle: *mut super::KirinHyphaEngine,
    out: *mut KirinSpectrumBatch,
    post_continuity: *mut u64,
    delta_continuity: *mut u64,
    watch_current: Option<bool>,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if handle.is_null()
            || out.is_null()
            || post_continuity.is_null()
            || delta_continuity.is_null()
        {
            return false;
        }
        let engine = unsafe { &*handle };
        if watch_current.is_some() {
            engine.watch_share.observe_spectrum_psb(None);
        }
        let Some(snapshot) = engine.poll_spectrum_batch() else {
            // try_view missed a busy lock, not an invalid observation. Enforce
            // explicit withdrawal but don't clear or renew an eligible receipt.
            if watch_current == Some(false) {
                engine.watch_share.observe_spectrum_compare(None, 0);
            }
            return false;
        };
        let span = snapshot.post_spectrum_history.continuity_span();
        let delta = snapshot.spectrum_timeline.continuity();
        if let Some(current) = watch_current {
            let observation = snapshot.difference.as_ref().filter(|_| {
                current
                    && snapshot.status == SpectrumViewStatus::Active
                    && snapshot.analysis_mode == AnalysisViewMode::Spectrum
            });
            engine
                .watch_share
                .observe_spectrum_compare(observation, delta);
        }
        let batch = to_c_spectrum_batch(snapshot);
        let post = post_identity_for(&batch.latest, span);
        unsafe {
            *out = batch;
            *post_continuity = post;
            *delta_continuity = delta;
        }
        true
    }))
    .unwrap_or(false)
}

const FOCUS_TRAIL_CAPACITY: usize = 48;

#[repr(C)]
pub struct KirinWatchSpectrumMarksV1 {
    sample_rate: u32,
    trail_count: u32,
    min_hz: f32,
    max_hz: f32,
    focus_hz: f32,
    shape: u8,
    have_mark: u8,
    reserved: [u8; 2],
    mark_end: i64,
    trail_end: [i64; FOCUS_TRAIL_CAPACITY],
    trail_db: [f32; FOCUS_TRAIL_CAPACITY],
    mark_db: [f32; SPECTRUM_BAND_COUNT],
    mark_valid: [u8; SPECTRUM_BAND_COUNT],
}

/// # Safety
/// The caller serializes the live handle with retirement. A non-null payload
/// must be valid and readable for the supplied ABI size.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_spectrum_marks(
    handle: *mut super::KirinHyphaEngine,
    payload: *const KirinWatchSpectrumMarksV1,
    size: usize,
) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        use kirin_measure::watch_link::SpectrumMarksInput;
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            let Some(engine) = (unsafe { handle.as_ref() }) else {
                return;
            };
            let row = if size == std::mem::size_of::<KirinWatchSpectrumMarksV1>() {
                unsafe { payload.as_ref() }
            } else {
                None
            };
            let Some(row) = row.filter(|r| {
                r.shape <= 1
                    && r.have_mark <= 1
                    && r.reserved == [0; 2]
                    && r.trail_count as usize <= FOCUS_TRAIL_CAPACITY
            }) else {
                engine.watch_share.observe_spectrum_marks(None);
                // PSB/MID-SIDE and lost visible ownership also close the F1 view.
                engine.watch_share.observe_spectrum_compare(None, 0);
                return;
            };
            let trail = std::array::from_fn::<_, FOCUS_TRAIL_CAPACITY, _>(|i| {
                (row.trail_end[i], row.trail_db[i])
            });
            engine
                .watch_share
                .observe_spectrum_marks(Some(SpectrumMarksInput {
                    rate: row.sample_rate,
                    min_hz: row.min_hz,
                    max_hz: row.max_hz,
                    shape: row.shape != 0,
                    focus_hz: row.focus_hz.is_finite().then_some(row.focus_hz),
                    trail: &trail[..row.trail_count as usize],
                    mark: (row.have_mark == 1).then_some((
                        row.mark_end,
                        &row.mark_db,
                        &row.mark_valid,
                    )),
                }));
        }));
    }));
}

fn post_identity_for(view: &KirinSpectrumView, span: Option<(i64, i64, u64)>) -> u64 {
    span.filter(|(start, end, _)| {
        view.post_has_data != 0 && (*start..=*end).contains(&view.presentation_end_samples)
    })
    .map_or(0, |(_, _, identity)| identity)
}

#[repr(C)]
pub struct KirinWatchSpectrumLowPeaksV1 {
    end_sample: i64,
    continuity: u64,
    sample_rate: u32,
    count: u32,
    hz: [f32; 3],
    db: [f32; 3],
}
/// # Safety
/// UI-thread caller must hold the live handle; a non-null payload must have the indicated ABI size.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_spectrum_low_peaks(
    handle: *mut super::KirinHyphaEngine,
    payload: *const KirinWatchSpectrumLowPeaksV1,
    size: usize,
) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let row = if size == std::mem::size_of::<KirinWatchSpectrumLowPeaksV1>() {
            unsafe { payload.as_ref() }
        } else {
            None
        };
        let Some(row) = row.filter(|p| p.count <= 3 && p.continuity != 0) else {
            engine.watch_share.observe_spectrum_low_peaks(None);
            return;
        };
        let points = std::array::from_fn::<_, 3, _>(|i| (row.hz[i], row.db[i]));
        engine.watch_share.observe_spectrum_low_peaks(Some(
            kirin_measure::watch_link::LowPeaksInput {
                rate: row.sample_rate,
                end: row.end_sample,
                continuity: row.continuity,
                points: &points[..row.count as usize],
            },
        ));
    }));
}

#[cfg(test)]
mod continuity_tests {
    use super::*;
    #[test]
    fn failed_poll_preserves_all_outputs_and_legacy_batch_layout() {
        let mut batch = super::super::to_c_spectrum_batch(Default::default());
        batch.count = 5;
        let (mut post, mut delta) = (123, 456);
        assert!(!unsafe {
            kirin_hypha_poll_spectrum_batch_continuous(
                std::ptr::null_mut(),
                &mut batch,
                &mut post,
                &mut delta,
            )
        });
        assert_eq!((batch.count, post, delta), (5, 123, 456));
        assert_eq!(std::mem::size_of::<KirinSpectrumBatch>(), 39_608);
        assert_eq!(std::mem::size_of::<KirinSpectrumView>(), 4_400);
    }
    #[test]
    fn a_join_cannot_borrow_a_newer_post_segments_identity() {
        let mut view = super::super::empty_c_spectrum();
        view.post_has_data = 1;
        for endpoint in [3000, 4800, 9600] {
            view.presentation_end_samples = endpoint;
            assert_eq!(post_identity_for(&view, Some((1600, 9600, 17))), 17);
        }
        view.presentation_end_samples = 4800;
        assert_eq!(post_identity_for(&view, Some((6400, 12800, 23))), 0);
        assert_eq!(post_identity_for(&view, None), 0);
        view.presentation_end_samples = 12800;
        assert_eq!(post_identity_for(&view, Some((6400, 12800, 23))), 23);
        view.post_has_data = 0;
        assert_eq!(post_identity_for(&view, Some((6400, 12800, 23))), 0);
    }
}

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

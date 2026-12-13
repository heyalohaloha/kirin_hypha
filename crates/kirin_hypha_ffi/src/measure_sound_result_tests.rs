use super::*;
use crate::measure_display_ffi::file_ffi::*;
use kirin_measure::{
    measure_export::read_local_json,
    meter_delta_history::TimeComparisonReason,
    meter_session::{TimeRawPoint, TimeSourceSpan, TimeWirePoint},
};
use std::ffi::c_void;

fn example() -> (TimeComparisonView, SoundPairPoint) {
    let span = TimeSourceSpan {
        epoch: 1,
        incarnation: 2,
        generation: 3,
        token: 4,
        sample_rate: 48000,
        channels: 2,
    };
    let post = TimeWirePoint {
        span,
        run: 1,
        observed: 24000,
        endpoint: Some(9600),
        clock: 1,
        usable: true,
        auxiliary: None,
        continuous_frames: 24000,
        latency_known: true,
        clock_origin: Some(-14400),
        playback_start: None,
        crest: None,
        timing: Default::default(),
        values: [Some(4.0); 6],
    };
    let pre = TimeWirePoint {
        span: TimeSourceSpan { token: 5, ..span },
        values: [Some(-20.0); 6],
        ..post
    };
    let view = TimeComparisonView {
        binding_revision: 1,
        pre_instance_id: "pre".into(),
        project_hash: "project".into(),
        owner_id: "owner".into(),
        post_instance_id: "post".into(),
        claimed_at_bits: 1,
        pre_span: pre.span,
        post_span: span,
        pre_run: 1,
        post_run: 1,
        cutoff: post.observed,
        point: Some(TimeRawPoint {
            wire: post,
            completed: Instant::now(),
        }),
        paired_pre: Some(pre),
        reason: TimeComparisonReason::Active,
        reference_window_pending: false,
        history: vec![],
    };
    let last = SoundPairPoint {
        observed: post.observed,
        pre_lufs_m: -20.0,
        post_lufs_m: -16.0,
        delta_lu: 4.0,
    };
    (view, last)
}

fn host() -> SoundHost<'static> {
    SoundHost {
        wrapper: Wrapper::Au,
        buffer_frames: 256,
        version: "1.1.60",
        daw: "Logic Pro",
    }
}

unsafe extern "C" fn sink(dest: *mut c_void, bytes: *const u8, len: usize) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { &mut *dest.cast::<Vec<u8>>() }
            .extend_from_slice(unsafe { std::slice::from_raw_parts(bytes, len) });
        1
    }))
    .unwrap_or(0)
}

#[test]
fn sound_result_exports_only_the_displayed_momentary_window_once() {
    let (mut view, last) = example();
    let mut bytes = Vec::<u8>::new();
    let dest = std::ptr::from_mut(&mut bytes).cast();
    unsafe {
        let owner = kirin_hypha_measure_display_owner_create();
        assert!(!owner.is_null());
        (*owner).observe_sound(&view, last, host()).unwrap();
        let token = kirin_hypha_measure_file_presentation_for_mode(owner, 1);
        assert_ne!(token, 0);
        assert_eq!(kirin_hypha_measure_file_presentation_for_mode(owner, 0), 0);
        assert_eq!(kirin_hypha_measure_file_presentation_for_mode(owner, 2), 0);
        let time = kirin_hypha_measure_result_time_ms(owner, token);
        assert!(time > 0);
        (*owner).observe_sound(&view, last, host()).unwrap();
        assert_eq!(
            kirin_hypha_measure_file_presentation_for_mode(owner, 1),
            token
        );
        let request = kirin_hypha_measure_file_prepare(owner, token);
        assert_ne!(request, 0);
        view.binding_revision += 1;
        assert!((*owner).observe_sound(&view, last, host()).is_none());
        assert_eq!(
            kirin_hypha_measure_file_write(owner, request, Some(sink), dest),
            1
        );
        assert_eq!(
            kirin_hypha_measure_file_write(owner, request, Some(sink), dest),
            0
        );
        let actual = read_local_json(bytes.as_slice()).unwrap();
        let mut expected =
            read_local_json(&include_bytes!("../tests/fixtures/measure_sound_v1.json")[..])
                .unwrap();
        expected.os = std::env::consts::OS.into();
        expected.measured_at_unix_ms = time;
        assert_eq!(actual, expected);
        (*owner).observe_sound(&view, last, host()).unwrap();
        assert_eq!(kirin_hypha_measure_result_time_ms(owner, token), 0);
        assert_eq!(kirin_hypha_measure_file_prepare(owner, token), 0);
        let current = kirin_hypha_measure_file_presentation_for_mode(owner, 1);
        let cancelled = kirin_hypha_measure_file_prepare(owner, current);
        assert_eq!(kirin_hypha_measure_file_cancel(owner, cancelled), 1);
        assert_eq!(
            kirin_hypha_measure_file_write(owner, cancelled, Some(sink), dest),
            0
        );
        kirin_hypha_measure_display_owner_destroy(owner);
    }
}

#[test]
fn sound_result_refuses_another_boundary_or_a_short_window() {
    let (mut view, mut last) = example();
    unsafe {
        let owner = kirin_hypha_measure_display_owner_create();
        assert!(!owner.is_null());
        last.observed -= 1;
        assert!((*owner).observe_sound(&view, last, host()).is_none());
        last.observed += 1;
        view.paired_pre.as_mut().unwrap().continuous_frames = 19199;
        assert!((*owner).observe_sound(&view, last, host()).is_none());
        view.paired_pre = None;
        assert!((*owner).observe_sound(&view, last, host()).is_none());
        assert_eq!(kirin_hypha_measure_file_presentation_for_mode(owner, 1), 0);
        kirin_hypha_measure_display_owner_destroy(owner);
    }
}

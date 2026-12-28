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
        pass: None,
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
fn sound_rejects_equal_frame_indices_from_different_rates() {
    let (mut view, point) = example();
    view.pre_span.sample_rate = 44_100;
    view.paired_pre.as_mut().unwrap().span.sample_rate = 44_100;
    unsafe {
        let owner = kirin_hypha_measure_display_owner_create();
        assert!(!owner.is_null());
        assert!((*owner).observe_sound(&view, point, host()).is_none());
        assert_eq!(kirin_hypha_measure_file_presentation_for_mode(owner, 1), 0);
        view.pre_span.sample_rate = view.post_span.sample_rate;
        view.paired_pre.as_mut().unwrap().span = view.pre_span;
        assert!((*owner).observe_sound(&view, point, host()).is_some());
        kirin_hypha_measure_display_owner_destroy(owner);
    }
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
        // Pin the externally consumed v1 envelope too: identity, portable readings and the exact
        // sample window are enough. Private callback leases and permission are not file fields.
        let wire: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
        let baseline: serde_json::Value =
            serde_json::from_slice(include_bytes!("../tests/fixtures/measure_sound_v1.json"))
                .unwrap();
        let keys = |d: &serde_json::Value| {
            d.as_object()
                .unwrap()
                .keys()
                .cloned()
                .collect::<std::collections::BTreeSet<_>>()
        };
        assert_eq!(keys(&wire), keys(&baseline));
        assert_eq!(keys(&wire["source"]), keys(&baseline["source"]));
        for (actual, expected) in wire["results"]
            .as_array()
            .unwrap()
            .iter()
            .zip(baseline["results"].as_array().unwrap())
        {
            assert_eq!(actual["id"], expected["id"]);
            assert_eq!(actual["unit"], expected["unit"]);
            for private in ["source_ns", "signal_user_generation", "permit"] {
                assert!(actual.get(private).is_none());
            }
        }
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

#[test]
fn sound_result_refuses_a_different_post_beside_the_proved_delta() {
    let (view, last) = example();
    unsafe {
        let owner = kirin_hypha_measure_display_owner_create();
        assert!(!owner.is_null());
        // Same plan, endpoint, PRE and admitted Delta; only the copied raw POST is wrong.
        let mismatch = SoundPairPoint {
            post_lufs_m: last.post_lufs_m + 0.125,
            ..last
        };
        assert!((*owner).observe_sound(&view, mismatch, host()).is_none());
        let non_finite = SoundPairPoint {
            post_lufs_m: f64::NAN,
            ..last
        };
        assert!((*owner).observe_sound(&view, non_finite, host()).is_none());
        assert_eq!(kirin_hypha_measure_file_presentation_for_mode(owner, 1), 0);
        assert!((*owner).observe_sound(&view, last, host()).is_some());
        assert_ne!(kirin_hypha_measure_file_presentation_for_mode(owner, 1), 0);
        kirin_hypha_measure_display_owner_destroy(owner);
    }
}

#[test]
fn sound_file_numeric_fields_survive_finer_precision_than_display() {
    for (pre, post) in [(-21.701, -21.752), (-9.991, -9.991), (-23.051, -17.939)] {
        let (mut view, mut point) = example();
        point.pre_lufs_m = pre;
        point.post_lufs_m = post;
        point.delta_lu = post - pre;
        view.point.as_mut().unwrap().wire.values[0] = Some(point.delta_lu);
        view.paired_pre.as_mut().unwrap().values[0] = Some(pre);
        let mut bytes = Vec::<u8>::new();
        let dest = std::ptr::from_mut(&mut bytes).cast();
        unsafe {
            let owner = kirin_hypha_measure_display_owner_create();
            assert!(!owner.is_null());
            assert!((*owner).observe_sound(&view, point, host()).is_some());
            let token = kirin_hypha_measure_file_presentation_for_mode(owner, 1);
            let request = kirin_hypha_measure_file_prepare(owner, token);
            assert_ne!(request, 0);
            assert_eq!(
                kirin_hypha_measure_file_write(owner, request, Some(sink), dest),
                1
            );
            kirin_hypha_measure_display_owner_destroy(owner);
        }
        let result: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
        let rows = result["results"].as_array().unwrap();
        assert_eq!(rows.len(), 3);
        for (row, (id, unit, value)) in rows.iter().zip([
            ("pre_lufs_m", "LUFS", pre),
            ("post_lufs_m", "LUFS", post),
            ("delta_lu", "LU", point.delta_lu),
        ]) {
            assert_eq!(row["id"].as_str(), Some(id));
            assert_eq!(row["unit"].as_str(), Some(unit));
            let observed = row["value"].as_f64().unwrap();
            assert!((observed - value).abs() <= f64::EPSILON * value.abs().max(1.0) * 2.0);
        }
    }
}

#[test]
fn sound_refuses_blank_host_or_product_labels_without_consuming_the_result() {
    for (version, daw) in [("  ", "Logic Pro"), ("1.1.60", " \t "), ("", "Logic Pro")] {
        let (view, point) = example();
        unsafe {
            let owner = kirin_hypha_measure_display_owner_create();
            let blank = SoundHost {
                version,
                daw,
                ..host()
            };
            assert!((*owner).observe_sound(&view, point, blank).is_none());
            assert_eq!(kirin_hypha_measure_file_presentation_for_mode(owner, 1), 0);
            assert!((*owner).observe_sound(&view, point, host()).is_some());
            kirin_hypha_measure_display_owner_destroy(owner);
        }
    }
}

#[test]
fn sound_v1_is_400ms_not_a_fixed_19200_frames_across_host_rates() {
    for rate in [44_100_u32, 48_000, 96_000] {
        let (mut view, mut point) = example();
        view.pre_span.sample_rate = rate;
        view.post_span.sample_rate = rate;
        let observed = u64::from(rate / 2);
        let end = i64::from(rate / 5);
        let frames = u64::from(rate) * 400 / 1000;
        for w in [
            &mut view.point.as_mut().unwrap().wire,
            view.paired_pre.as_mut().unwrap(),
        ] {
            w.span.sample_rate = rate;
            w.observed = observed;
            w.endpoint = Some(end);
            w.continuous_frames = observed;
            w.clock_origin = Some(end - observed as i64);
        }
        point.observed = observed;
        view.cutoff = observed;
        let mut bytes = Vec::<u8>::new();
        unsafe {
            let owner = kirin_hypha_measure_display_owner_create();
            assert!(!owner.is_null());
            (*owner)
                .observe_sound(&view, point, host())
                .expect("aligned 400ms report");
            let token = kirin_hypha_measure_file_presentation_for_mode(owner, 1);
            let request = kirin_hypha_measure_file_prepare(owner, token);
            assert_ne!(request, 0);
            assert_eq!(
                kirin_hypha_measure_file_write(
                    owner,
                    request,
                    Some(sink),
                    std::ptr::from_mut(&mut bytes).cast()
                ),
                1
            );
            kirin_hypha_measure_display_owner_destroy(owner);
        }
        let doc: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(doc["sample_rate_hz"].as_u64(), Some(u64::from(rate)));
        assert_eq!(
            doc["source"]["start_sample"].as_i64(),
            Some(end - frames as i64)
        );
        assert_eq!(doc["source"]["end_sample_exclusive"].as_i64(), Some(end));
        assert_eq!(doc["plan"]["duration_samples"].as_u64(), Some(frames));
        let r = doc["results"].as_array().unwrap();
        assert_eq!(r.len(), 3);
        for (row, (id, unit, value)) in r.iter().zip([
            ("pre_lufs_m", "LUFS", -20.),
            ("post_lufs_m", "LUFS", -16.),
            ("delta_lu", "LU", 4.),
        ]) {
            assert_eq!(row["id"], id);
            assert_eq!(row["unit"], unit);
            assert_eq!(row["value"].as_f64(), Some(value));
        }
    }
}

#[test]
fn n1754_sound_save_exact_400ms_not_ten_second_plot() {
    for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
        let aperture = u64::from(rate) * 4 / 10;
        for end in [
            -1_i64,
            0,
            1,
            i64::from(rate) * 10 + 13,
            i64::from(rate) * 3 * 3600 + 1,
        ] {
            let (mut view, mut last) = example();
            let mut pre = view.paired_pre.unwrap();
            let mut post = view.point.as_ref().unwrap().wire;
            for point in [&mut pre, &mut post] {
                point.span.sample_rate = rate;
                point.endpoint = Some(end);
                point.observed = aperture;
                point.continuous_frames = aperture;
                point.clock_origin = Some(end - aperture as i64);
            }
            view.pre_span = pre.span;
            view.post_span = post.span;
            view.cutoff = aperture;
            view.paired_pre = Some(pre);
            view.point.as_mut().unwrap().wire = post;
            last.observed = aperture;
            unsafe {
                let owner = kirin_hypha_measure_display_owner_create();
                assert!(!owner.is_null());
                let mut short = view.clone();
                short.point.as_mut().unwrap().wire.continuous_frames = aperture - 1;
                assert!((*owner).observe_sound(&short, last, host()).is_none());
                let mut mismatch = view.clone();
                mismatch.paired_pre.as_mut().unwrap().endpoint = Some(end - 1);
                assert!((*owner).observe_sound(&mismatch, last, host()).is_none());
                assert!((*owner).observe_sound(&view, last, host()).is_some());
                let token = kirin_hypha_measure_file_presentation_for_mode(owner, 1);
                let request = kirin_hypha_measure_file_prepare(owner, token);
                assert_ne!(request, 0);
                let mut bytes = Vec::<u8>::new();
                let dest = std::ptr::from_mut(&mut bytes).cast();
                assert_eq!(
                    kirin_hypha_measure_file_write(owner, request, Some(sink), dest),
                    1
                );
                let val: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
                assert_eq!(val["source"]["end_sample_exclusive"].as_i64(), Some(end));
                assert_eq!(
                    val["source"]["start_sample"].as_i64(),
                    Some(end - aperture as i64)
                );
                assert_eq!(val["plan"]["duration_samples"].as_u64(), Some(aperture));
                assert_eq!(val["sample_rate_hz"].as_u64(), Some(u64::from(rate)));
                assert_eq!(val["results"][2]["value"].as_f64(), Some(4.));
                println!(
                    "SOUND_RANGE\t{rate}\t{end}\t{}\t{aperture}\tPASS",
                    end - aperture as i64
                );
                kirin_hypha_measure_display_owner_destroy(owner);
            }
        }
    }
}
include!("measure_sound_result_more_tests.rs");

use super::super::trial::{native::*, u07q::*};
use super::*;
use serde_json::json;
use std::ptr;

fn request() -> serde_json::Value {
    let row = json!({"os_build":"macOS 22C1","architecture":"x86_64","executable":"REAPER",
        "host_version":"7 / build 9","wrapper":2,"rate_hz":48000,"frames":256,
        "buffer_frames":256,"precision":32,"channels":1});
    json!({"pin":row,"pre":row,"post":row,"project":"project","pre_id":"first",
        "post_id":"second","tone":false,"peak_dbfs":-20})
}

fn block() -> KirinSignalRtFacts {
    KirinSignalRtFacts {
        prepare_epoch: 8,
        route_plan: 1,
        route_prepare_epoch: 2,
        exact_pair: 3,
        callback_ns: 1,
        clock_id: 5,
        clock_epoch: 2,
        capture_offset: 0,
        render_position: 0,
        project_position: 0,
        rate_hz: 48000,
        buffer_frames: 256,
        frames: 256,
        input_peak: 0.,
        wrapper: 2,
        precision: 32,
        channels: 1,
        transport: 1,
        recording: 1,
        offline: 1,
        bypassed: 1,
        render_source: CaptureClockSource::AudioRenderTimeline as u8,
        position_valid: 1,
        peak_valid: 1,
        output_reserved: 0,
    }
}

#[test]
fn foreign_row_and_unreported_buffer_fail_before_both_ports() {
    for key in [
        "host_version",
        "os_build",
        "frames",
        "buffer_frames",
        "channels",
        "precision",
    ] {
        let mut v = request();
        v["post"][key] = json!(0);
        let bytes = v.to_string();
        unsafe {
            assert!(kirin_u07q_create(bytes.as_ptr(), bytes.len(), 1, 2, 3, 8, 9).is_null());
        }
    }
}

#[test]
fn press_requires_real_post_then_stop_preserves_the_quiet_fence() {
    unsafe {
        let bytes = request().to_string();
        let session = kirin_u07q_create(bytes.as_ptr(), bytes.len(), 1, 2, 3, 8, 9);
        assert!(!session.is_null());
        let owner = kirin_u07q_prepare(session, 1);
        assert!(!owner.is_null());
        assert!(kirin_u07q_prepare(session, 2).is_null());
        let pre = kirin_hypha_signal_trial_pre(owner);
        let post = kirin_hypha_signal_trial_post(owner);
        assert_eq!(kirin_hypha_signal_trial_start(owner, 1, 1500), 0);
        let mut f = block();
        let mut audio = [-0.0f32; 256];
        let input = [0.0f32; 256];
        let mut written = 0;
        for i in 0..106 {
            f.callback_ns += 5_333_333;
            f.render_position += 256;
            f.prepare_epoch = 8;
            let r = kirin_hypha_signal_pre_rt_block(
                pre,
                &f,
                audio.as_mut_ptr(),
                ptr::null_mut(),
                &mut written,
            );
            if i < 101 {
                assert_eq!((r, written), (PASSIVE, 0));
                assert!(audio.iter().all(|x| x.to_bits() == (-0.0f32).to_bits()));
            } else if i == 101 {
                assert_eq!((r, written), (WROTE_OR_MUTED, 256));
                assert!(audio.iter().any(|&x| x != 0.));
                kirin_hypha_signal_trial_stop(owner);
            } else {
                assert_eq!((r, written), (PASSIVE, 0));
            }
            if i == 100 {
                assert_eq!(kirin_hypha_signal_trial_start(owner, 1, 1500), 1);
                kirin_hypha_signal_trial_service(owner);
            }
            f.prepare_epoch = 9;
            f.callback_ns += 1;
            let r = kirin_hypha_signal_post_rt_block(
                post,
                &f,
                input.as_ptr(),
                audio.as_mut_ptr(),
                ptr::null_mut(),
            );
            if i < 100 {
                assert_eq!(r, PASSIVE);
            }
            if i == 100 {
                assert_ne!(r & CONFIRMED_CLEAR, 0);
                assert!(audio.iter().all(|&x| x.to_bits() == 0));
                f.capture_offset += 256;
            }
            if i == 102 {
                assert_eq!(r & 3, TAIL_ACTIVE);
            }
            kirin_hypha_signal_trial_service(owner);
            if i == 103 {
                assert_eq!(kirin_hypha_signal_trial_release_tail(owner), 1);
            }
        }
        assert_eq!(kirin_hypha_signal_trial_reclaimed(owner), 1);
        assert_eq!(kirin_hypha_signal_trial_start(owner, 2, 1500), 0);
        assert_eq!(
            kirin_u07q_conclude(session, owner, ptr::null(), ptr::null(), 0, 0, 0),
            0
        );
        kirin_hypha_signal_trial_destroy(owner);
        kirin_u07q_destroy(session);
    }
}

#[test]
fn seven_fresh_presses_and_independent_taps_are_required() {
    for leak in [true, false] {
        let bytes = request().to_string();
        unsafe {
            let session = kirin_u07q_create(bytes.as_ptr(), bytes.len(), 1, 2, 3, 8, 9);
            assert!(!session.is_null());
            let mut f = block();
            for take in 1..=7 {
                let owner = kirin_u07q_prepare(session, take);
                assert!(!owner.is_null());
                let pre = kirin_hypha_signal_trial_pre(owner);
                let post = kirin_hypha_signal_trial_post(owner);
                f.capture_offset = 0;
                let mut m = ptr::null();
                let mut length = 0;
                let mut origin = 0;
                let mut a = Vec::new();
                let mut b = Vec::new();
                let mut release = 0;
                for i in 0..1100 {
                    let mut audio = [0.0f32; 256];
                    let mut written = 0;
                    f.prepare_epoch = 8;
                    f.callback_ns += 5_333_333;
                    f.render_position += 256;
                    kirin_hypha_signal_pre_rt_block(
                        pre,
                        &f,
                        audio.as_mut_ptr(),
                        ptr::null_mut(),
                        &mut written,
                    );
                    if i <= 100 {
                        assert_eq!(written, 0);
                    }
                    if i == 100 {
                        assert_eq!(kirin_hypha_signal_trial_start(owner, take, 1500), 1);
                        assert_eq!(kirin_hypha_signal_trial_start(owner, take + 1, 1500), 0);
                    }
                    let input = audio;
                    f.prepare_epoch = 9;
                    f.callback_ns += 1;
                    let status = kirin_hypha_signal_post_rt_block(
                        post,
                        &f,
                        input.as_ptr(),
                        audio.as_mut_ptr(),
                        ptr::null_mut(),
                    );
                    if status & CAPTURED != 0 {
                        f.capture_offset += 256;
                    }
                    if i >= 100 {
                        a.extend_from_slice(&input);
                        b.extend_from_slice(&audio);
                        assert!(audio.iter().all(|&s| s == 0.));
                    }
                    kirin_hypha_signal_trial_service(owner);
                    let polled = kirin_u07q_poll(session, &mut m, &mut length, &mut origin);
                    assert_ne!(polled, 0);
                    if polled == 2 {
                        release += 1;
                        if release == 3 {
                            assert_eq!(kirin_hypha_signal_trial_release_tail(owner), 1);
                        }
                    }
                    if kirin_hypha_signal_trial_reclaimed(owner) != 0 {
                        break;
                    }
                }
                assert_eq!(kirin_hypha_signal_trial_reclaimed(owner), 1);
                assert!(!m.is_null() && length > 0 && length <= a.len());
                assert_eq!(slice::from_raw_parts(m, length), &a[..length]);
                if leak {
                    b[512] = 0.01;
                }
                let verdict = kirin_u07q_conclude(
                    session,
                    owner,
                    a.as_ptr(),
                    b.as_ptr(),
                    a.len(),
                    origin,
                    origin + a.len() as i64,
                );
                kirin_hypha_signal_trial_destroy(owner);
                if leak {
                    assert_eq!(verdict, 0);
                    assert!(kirin_u07q_prepare(session, 2).is_null());
                    break;
                }
                assert_eq!(verdict, if take == 7 { 2 } else { 1 });
            }
            assert!(kirin_u07q_prepare(session, 8).is_null());
            kirin_u07q_destroy(session);
        }
    }
}

#[test]
fn double_callback_cannot_borrow_a_float_pin_even_after_press() {
    let bytes = request().to_string();
    unsafe {
        let session = kirin_u07q_create(bytes.as_ptr(), bytes.len(), 1, 2, 3, 8, 9);
        let owner = kirin_u07q_prepare(session, 1);
        assert!(!owner.is_null());
        let pre = kirin_hypha_signal_trial_pre(owner);
        let post = kirin_hypha_signal_trial_post(owner);
        let mut f = block();
        let mut written = 0;
        let mut input = [0.0f32; 256];
        for _ in 0..100 {
            f.callback_ns += 5_333_333;
            f.render_position += 256;
            kirin_hypha_signal_pre_rt_block(
                pre,
                &f,
                input.as_mut_ptr(),
                ptr::null_mut(),
                &mut written,
            );
            assert_eq!(written, 0);
        }
        assert_eq!(kirin_hypha_signal_trial_start(owner, 1, 1500), 1);
        let mut output = [1.0 + f64::EPSILON; 256];
        output[0] = -0.0;
        let before = output.map(f64::to_bits);
        f.precision = 64;
        f.prepare_epoch = 9;
        f.callback_ns += 1;
        assert_eq!(
            kirin_hypha_signal_post_rt_block_f64(
                post,
                &f,
                input.as_ptr(),
                output.as_mut_ptr(),
                ptr::null_mut()
            ),
            PASSIVE
        );
        assert_eq!(output.map(f64::to_bits), before);
        f.prepare_epoch = 8;
        f.callback_ns += 5_333_333;
        f.render_position += 256;
        assert_eq!(
            kirin_hypha_signal_pre_rt_block_f64(
                pre,
                &f,
                output.as_mut_ptr(),
                ptr::null_mut(),
                &mut written
            ),
            PASSIVE
        );
        assert_eq!(written, 0);
        assert_eq!(output.map(f64::to_bits), before);
        kirin_hypha_signal_trial_destroy(owner);
        kirin_u07q_destroy(session);
    }
}

#[path = "measure_u07q_terminal_coverage_tests.rs"]
mod terminal_coverage;

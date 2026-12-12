use super::super::trial::{native::*, u07q::*};
use super::*;
use serde_json::json;

fn request() -> serde_json::Value {
    let row = json!({"os_build":"macOS 22C1","architecture":"x86_64","executable":"REAPER",
        "host_version":"7 / build 9","wrapper":2,"rate_hz":48000,"frames":256,
        "buffer_frames":256,"precision":32,"channels":1});
    json!({"pin":row,"pre":row,"post":row,"project":"project","pre_id":"first",
        "post_id":"second","tone":false})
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

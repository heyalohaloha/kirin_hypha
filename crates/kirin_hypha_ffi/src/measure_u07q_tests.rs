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
        assert_eq!(kirin_u07q_pre_stop_ack(owner), 0);
        let pre = kirin_hypha_signal_trial_pre(owner);
        let post = kirin_hypha_signal_trial_post(owner);
        assert_eq!(kirin_hypha_signal_trial_start(owner, 1, 1500), 0);
        let mut f = block();
        let mut audio = [-0.0f32; 256];
        let input = [0.0f32; 256];
        let mut written = 0;
        for i in 0..111 {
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
            if i == 104 {
                f.exact_pair += 1;
            }
            let r = kirin_hypha_signal_post_rt_block(
                post,
                &f,
                input.as_ptr(),
                audio.as_mut_ptr(),
                ptr::null_mut(),
            );
            if i == 104 {
                f.exact_pair -= 1;
            }
            if i < 100 {
                assert_eq!(r, PASSIVE);
            }
            if i == 100 {
                assert_ne!(r & CONFIRMED_CLEAR, 0);
                assert!(audio.iter().all(|&x| x.to_bits() == 0));
                f.capture_offset += 256;
            }
            if (102..=106).contains(&i) {
                assert_eq!(r & 3, TAIL_ACTIVE);
            }
            kirin_hypha_signal_trial_service(owner);
            if i == 103 || i == 107 {
                assert_eq!(kirin_u07q_pre_stop_ack(owner), 1);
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
            // Match the native route bound by create. The old fixture used
            // unrelated clock 5; that cannot exercise a successful conclusion.
            f.clock_id = f.route_plan;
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
                let mut audit = TinyTapAudit::default();
                let verdict = kirin_u07q_conclude_with_tiny_audit(
                    session,
                    owner,
                    a.as_ptr(),
                    b.as_ptr(),
                    a.len(),
                    origin,
                    origin + a.len() as i64,
                    &mut audit,
                );
                assert_eq!(audit.tiny_flush_count, 0);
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

// A fresh, entirely synthetic take per mutation. Neither a DAW
// capture nor a reason to reclassify old evidence. Test the saving ABI itself.
#[test]
fn stereo_512_only_signed_zeros_may_change() {
    enum Change {
        Unchanged,
        Zero,
        OneUlp,
        Tiny,
        Nan,
        Inf,
        Leak,
        Loud,
        BadB,
        Late,
        ForeignClock,
        NativeLeading,
    }
    use Change::*;
    for change in [
        Unchanged,
        Zero,
        OneUlp,
        Tiny,
        Nan,
        Inf,
        Leak,
        Loud,
        BadB,
        Late,
        ForeignClock,
        NativeLeading,
    ] {
        let mut v = request();
        for role in ["pin", "pre", "post"] {
            v[role]["frames"] = json!(512);
            v[role]["buffer_frames"] = json!(512);
            v[role]["channels"] = json!(2);
        }
        let source = if matches!(change, NativeLeading) {
            CaptureClockSource::AudioRenderTimeline
        } else {
            CaptureClockSource::StoppedPair
        };
        v["clock_source"] = json!(source as u8);
        let bytes = v.to_string();
        let mut f = block();
        f.route_prepare_epoch = 1;
        f.clock_epoch = 1;
        f.clock_id = if matches!(change, ForeignClock) { 5 } else { 1 };
        f.render_source = source as u8;
        f.frames = 512;
        f.buffer_frames = 512;
        f.channels = 2;
        f.render_position = 282112 - 101 * 512;
        unsafe {
            let session = kirin_u07q_create(bytes.as_ptr(), bytes.len(), 1, 1, 3, 8, 9);
            assert!(!session.is_null());
            let owner = kirin_u07q_prepare(session, 1);
            assert!(!owner.is_null());
            let pre = kirin_hypha_signal_trial_pre(owner);
            let post = kirin_hypha_signal_trial_post(owner);
            let (mut a, mut b) = (Vec::new(), Vec::new());
            let (mut m, mut len, mut origin) = (ptr::null(), 0, 0);
            let mut release = 0;
            for i in 0..800 {
                let (mut l, mut r) = ([0.0f32; 512], [0.0f32; 512]);
                f.prepare_epoch = 8;
                f.callback_ns += 10_666_666;
                f.render_position += 512;
                let mut written = 0;
                kirin_hypha_signal_pre_rt_block(
                    pre,
                    &f,
                    l.as_mut_ptr(),
                    r.as_mut_ptr(),
                    &mut written,
                );
                if i == 100 {
                    assert_eq!(kirin_hypha_signal_trial_start(owner, 1, 1500), 1);
                }
                let input: Vec<_> = l.iter().zip(&r).flat_map(|(&l, &r)| [l, r]).collect();
                f.prepare_epoch = 9;
                f.callback_ns += 1;
                let status = kirin_hypha_signal_post_rt_block(
                    post,
                    &f,
                    input.as_ptr(),
                    l.as_mut_ptr(),
                    r.as_mut_ptr(),
                );
                if status & CAPTURED != 0 {
                    f.capture_offset += 512;
                }
                if i >= 100 {
                    a.extend(input);
                    b.extend(l.iter().zip(&r).flat_map(|(&l, &r)| [l, r]));
                }
                kirin_hypha_signal_trial_service(owner);
                let poll = kirin_u07q_poll(session, &mut m, &mut len, &mut origin);
                assert_ne!(poll, 0);
                if poll == 2 {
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
            assert_eq!(origin, 282112);
            assert!(len > 0 && len <= a.len() && !m.is_null());
            assert_eq!(slice::from_raw_parts(m, len), &a[..len]);
            let tail = 135679 * 2;
            assert_eq!(a[tail].to_bits(), (-0.0f32).to_bits());
            assert_eq!(a[tail + 1].to_bits(), (-0.0f32).to_bits());
            if !matches!(change, Unchanged | NativeLeading) {
                a[tail..=tail + 1].fill(0.);
            }
            let i = 514 * 2 + 1;
            match change {
                Unchanged | Zero => {}
                OneUlp => a[i] = f32::from_bits(a[i].to_bits() ^ 1),
                Tiny => a[1024] = f32::from_bits(1),
                Nan => a[i] = f32::NAN,
                Inf => a[i] = f32::NEG_INFINITY,
                Leak => b[1] = 1e-7,
                Loud => b[1] = -1.01e-7,
                BadB => b[1] = f32::NAN,
                Late => origin += 1,
                ForeignClock => {}
                NativeLeading => {
                    // Comparable native-clock tap shape: 960 leading frames,
                    // unchanged -0 endpoint and nonzero B below threshold.
                    origin -= 448;
                    a.splice(0..0, [0.; 896]);
                    b.splice(0..0, [1e-10; 896]);
                    assert_eq!(a[136127 * 2].to_bits(), (-0.0f32).to_bits());
                }
            }
            let mut audit = TapAudit::default();
            let verdict = kirin_u07q_conclude_with_audit(
                session,
                owner,
                a.as_ptr(),
                b.as_ptr(),
                a.len(),
                origin,
                origin + (a.len() / 2) as i64,
                &mut audit,
            );
            kirin_hypha_signal_trial_destroy(owner);
            kirin_u07q_destroy(session);
            assert_eq!(
                verdict,
                u8::from(matches!(change, Unchanged | Zero | NativeLeading)),
                "{audit:?}"
            );
            let expected = match change {
                Unchanged | NativeLeading => (4, 0, 0, 0),
                Zero => (4, 0, 0, 2),
                OneUlp | Nan | Inf => (3, 514, 1, 2),
                Tiny => (3, 512, 0, 2),
                Leak | Loud | BadB => (2, 0, 1, 2),
                Late => (1, 0, 0, 0),
                ForeignClock => (0, 0, 0, 0),
            };
            assert_eq!(
                (
                    audit.state,
                    audit.frame,
                    audit.channel,
                    audit.zero_sign_changes
                ),
                expected
            );
        }
    }
}

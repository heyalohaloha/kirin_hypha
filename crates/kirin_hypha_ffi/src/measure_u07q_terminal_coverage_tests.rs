// Only in the existing isolated U07Q test lane. No runtime approval changes.
use super::*;

#[test]
fn terminal_288_write_keeps_exact_post_clear_but_never_rearms_pre() {
    const BLOCK: usize = 480;
    const FINAL: u32 = 288;
    const PRECEDING: u32 = 134_880;
    for before_or_between_or_after in 0..3 {
        unsafe {
            let mut config = request();
            for key in ["pin", "pre", "post"] {
                config[key]["frames"] = json!(BLOCK);
                config[key]["buffer_frames"] = json!(BLOCK);
            }
            let bytes = config.to_string();
            let session = kirin_u07q_create(bytes.as_ptr(), bytes.len(), 1, 2, 3, 8, 9);
            assert!(!session.is_null());
            let owner = kirin_u07q_prepare(session, 1);
            assert!(!owner.is_null());
            let pre = kirin_hypha_signal_trial_pre(owner);
            let post = kirin_hypha_signal_trial_post(owner);
            let mut f = block();
            f.frames = BLOCK as u32;
            f.buffer_frames = f.frames;
            let mut written_total = 0;
            let mut post_done = false;
            let mut following = 0;
            for i in 0..1200 {
                let mut audio = [0.0f32; BLOCK];
                let mut written = 0;
                f.prepare_epoch = 8;
                f.callback_ns += 10_000_000;
                f.render_position += BLOCK as i64;
                let cancelled_before_terminal =
                    before_or_between_or_after == 0 && written_total == PRECEDING && !post_done;
                if cancelled_before_terminal {
                    // A completion before the final write cannot be asserted.
                    // A real early stop must not gain either a write or a proof.
                    kirin_hypha_signal_trial_stop(owner);
                    kirin_hypha_signal_trial_service(owner);
                }
                kirin_hypha_signal_pre_rt_block(
                    pre,
                    &f,
                    audio.as_mut_ptr(),
                    ptr::null_mut(),
                    &mut written,
                );
                if post_done || cancelled_before_terminal {
                    assert_eq!(written, 0);
                }
                if i == 64 {
                    assert_eq!(kirin_hypha_signal_trial_start(owner, 1, 1500), 1);
                }
                let terminal = written > 0 && written < f.frames;
                if terminal {
                    assert_eq!((written_total, written), (PRECEDING, FINAL));
                    if before_or_between_or_after == 1 {
                        kirin_hypha_signal_trial_service(owner);
                    }
                }
                written_total += written;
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
                    f.capture_offset += BLOCK as u64;
                }
                if terminal {
                    assert_eq!(
                        status & (CONFIRMED_CLEAR | CAPTURED),
                        CONFIRMED_CLEAR | CAPTURED
                    );
                    assert!(audio.iter().all(|sample| sample.to_bits() == 0));
                }
                if cancelled_before_terminal {
                    assert_eq!(status & CONFIRMED_CLEAR, 0);
                }
                if post_done {
                    following += 1;
                }
                if terminal || cancelled_before_terminal {
                    post_done = true;
                }
                kirin_hypha_signal_trial_service(owner);
                if following == 2 {
                    break;
                }
            }
            assert!(post_done && following == 2);
            assert_eq!(
                written_total,
                PRECEDING
                    + if before_or_between_or_after == 0 {
                        0
                    } else {
                        FINAL
                    }
            );
            kirin_hypha_signal_trial_stop(owner);
            kirin_hypha_signal_trial_destroy(owner);
            kirin_u07q_destroy(session);
        }
    }
}

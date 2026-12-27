//! Ordinary absent-engine and absent-format contracts; no real host, filesystem, or audio output.
use kirin_hypha_ffi::*;
use std::ptr::null_mut;

#[test]
fn absent_create_zero_rate() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let roles = [1u8, 2u8];
        let p = channel_abi::kirin_hypha_create(0, roles.as_ptr(), 2);
        if !p.is_null() {
            kirin_hypha_destroy(p);
            panic!("absent rate must not create an engine");
        }
    }
}

#[test]
fn absent_signal_state() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert_eq!(kirin_hypha_get_signal_state(null_mut()), 0);
    }
}

#[test]
fn absent_set_signal() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        kirin_hypha_set_signal_state(null_mut(), 0);
    }
}

#[test]
fn absent_host_active() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        kirin_hypha_set_host_component_active(null_mut(), false);
    }
}

#[test]
fn absent_reference_audition() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_set_reference_audition_active(
            null_mut(),
            false
        ));
    }
}

#[test]
fn absent_visible_spectrum() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_set_spectrum_visible(null_mut(), true));
    }
}

#[test]
fn absent_visible_perceptual() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_set_perceptual_visible(null_mut(), true));
    }
}

#[test]
fn absent_visible_absolute() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_set_absolute_visible(null_mut(), true));
    }
}

#[test]
fn absent_spectrum_mode() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_set_spectrum_channel_mode(null_mut(), 0));
    }
}

#[test]
fn absent_pair_status() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert_eq!(kirin_hypha_pair_status(null_mut()), 0);
    }
}

#[test]
fn absent_measure_alive() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_measure_alive(null_mut()));
    }
}

#[test]
fn absent_heartbeat() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_heartbeat_live(null_mut()));
    }
}

#[test]
fn absent_record_conflict() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_record_exclusion_conflict(null_mut()));
    }
}

#[test]
fn absent_record_ack() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_record_acknowledged(null_mut()));
    }
}

#[test]
fn absent_preset() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_preset_available(null_mut()));
    }
}

#[test]
fn absent_recording() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(!kirin_hypha_is_recording(null_mut()));
    }
}

#[test]
fn absent_record_error() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut output = [0 as std::os::raw::c_char; 16];
        assert!(!kirin_hypha_record_error_message(
            null_mut(),
            output.as_mut_ptr(),
            output.len()
        ));
        assert_eq!(output, [0; 16]);
    }
}

#[test]
fn absent_result() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinMeasureResult>::uninit();
        assert!(!kirin_hypha_poll_result(null_mut(), out.as_mut_ptr()));
    }
}

#[test]
fn absent_session() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinSessionSummary>::uninit();
        assert!(!kirin_hypha_poll_session(null_mut(), out.as_mut_ptr()));
    }
}

#[test]
fn absent_delta() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinDelta>::uninit();
        assert!(!kirin_hypha_poll_delta(null_mut(), out.as_mut_ptr()));
    }
}

#[test]
fn absent_spectrum() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinSpectrumView>::uninit();
        assert!(!kirin_hypha_poll_spectrum(null_mut(), out.as_mut_ptr()));
    }
}

#[test]
fn absent_spectrum_batch() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinSpectrumBatch>::uninit();
        assert!(!kirin_hypha_poll_spectrum_batch(
            null_mut(),
            out.as_mut_ptr()
        ));
    }
}

#[test]
fn absent_perceptual() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinPerceptualView>::uninit();
        assert!(!kirin_hypha_poll_perceptual(null_mut(), out.as_mut_ptr()));
    }
}

#[test]
fn absent_perceptual_batch() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinPerceptualBatch>::uninit();
        assert!(!kirin_hypha_poll_perceptual_batch(
            null_mut(),
            out.as_mut_ptr()
        ));
    }
}

#[test]
fn absent_absolute() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinAbsoluteBatch>::uninit();
        assert!(!kirin_hypha_poll_absolute_batch(
            null_mut(),
            out.as_mut_ptr()
        ));
    }
}

#[test]
fn absent_owners() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinAnalysisOwners>::uninit();
        assert!(!kirin_hypha_poll_analysis_owners(
            null_mut(),
            out.as_mut_ptr()
        ));
    }
}

#[test]
fn absent_record_display() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinRecordDisplay>::uninit();
        assert!(!kirin_hypha_poll_record_display(
            null_mut(),
            out.as_mut_ptr()
        ));
    }
}

#[test]
fn absent_identity_v2() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        let mut out = std::mem::MaybeUninit::<KirinIdentityV2>::uninit();
        assert!(!kirin_hypha_get_identity_v2(null_mut(), out.as_mut_ptr()));
    }
}

#[test]
fn absent_abi_contract() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        abi_contract::kirin_hypha_abi_contract(null_mut());
    }
}

#[test]
fn absent_create_unset_channels() {
    // SAFETY: no engine is present; all output regions supplied below have the declared type and size.
    unsafe {
        assert!(channel_abi::kirin_hypha_create(48_000, std::ptr::null(), 0).is_null());
    }
}

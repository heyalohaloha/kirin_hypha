use super::Session;

// Only compiled for the qualification feature. Read on the sole control
// worker after conclude; this is observation, not another permit.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct QualificationEvidence {
    pub(super) valid: u32,
    pub(super) channels: u32,
    pub(super) rate: u32,
    pub(super) sync_frames: u32,
    pub(super) program_frames: u64,
    pub(super) a_reference_frame: i64,
    pub(super) m_offset_frames: u64,
    pub(super) input_frames: u64,
    pub(super) lag: [f64; 2],
    pub(super) normalized_peak: [f64; 2],
    pub(super) b_max: f64,
    pub(super) program_digest: [u8; 32],
}

/// # Safety
/// Sole control worker, valid session and writable output. No audio-thread use.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_qualification_evidence(
    s: *const Session,
    output: *mut QualificationEvidence,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if output.is_null() {
            return 0;
        }
        let Some(s) = (unsafe { s.as_ref() }) else {
            return 0;
        };
        if s.evidence.valid != 1 {
            return 0;
        }
        unsafe {
            *output = s.evidence;
        }
        1
    }))
    .unwrap_or(0)
}

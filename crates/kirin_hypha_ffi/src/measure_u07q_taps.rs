//! U07Q only, on the saving thread. Indices start at the A/B overlap, not DAW time.
use super::*;

#[derive(Default, Debug)]
#[repr(C)]
pub struct TapAudit {
    // 0 not reached, 1 invalid span, 2 B not silent, 3 A mismatch, 4 taps match.
    pub state: u64,
    pub frame: u64,
    pub channel: u64,
    pub zero_sign_changes: u64,
}

impl TapAudit {
    pub(super) fn compare(
        &mut self,
        a: &[f32],
        b: &[f32],
        reference: &[f32],
        channels: usize,
        start: usize,
    ) -> Option<()> {
        self.state = 1;
        let offset = start.checked_mul(channels)?;
        let emitted = a
            .get(offset..)?
            .get(..reference.len().checked_mul(channels)?)?;
        // B still covers the entire overlap and still has precedence on failure.
        let leak = b.iter().position(|s| !s.is_finite() || s.abs() >= 1e-7);
        let mut mismatch = None;
        for (i, &actual) in emitted.iter().enumerate() {
            let expected = reference[i / channels];
            let (x, y) = (actual.to_bits(), expected.to_bits());
            if x == y && actual.is_finite() {
                continue;
            }
            // Check the encodings, not float equality: a subnormal is NOT zero
            // even when the host flushes denormal operands to zero.
            if x << 1 == 0 && y << 1 == 0 {
                self.zero_sign_changes += 1;
            } else if mismatch.is_none() {
                mismatch = Some(offset + i);
            }
        }
        if let Some(index) = leak.or(mismatch) {
            self.state = if leak.is_some() { 2 } else { 3 };
            self.frame = (index / channels) as u64;
            self.channel = (index % channels) as u64;
            return None;
        }
        self.state = 4;
        Some(())
    }
}
/// # Safety
/// Reclaimed live owner/unique session, two distinct continuous calibrated tap buffers.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_conclude(
    s: *mut Session,
    owner: *mut KirinSignalTrialOwner,
    a: *const f32,
    b: *const f32,
    samples: usize,
    first: i64,
    end: i64,
) -> u8 {
    unsafe {
        kirin_u07q_conclude_with_audit(
            s,
            owner,
            a,
            b,
            samples,
            first,
            end,
            &mut TapAudit::default(),
        )
    }
}

/// # Safety
/// Reclaimed live owner/unique session, two distinct continuous calibrated tap buffers.
/// audit is one live, writable, uniquely borrowed record disjoint from all inputs.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_conclude_with_audit(
    s: *mut Session,
    owner: *mut KirinSignalTrialOwner,
    a: *const f32,
    b: *const f32,
    samples: usize,
    first: i64,
    end: i64,
    audit: *mut TapAudit,
) -> u8 {
    // A panic must not cross the C ABI; it reads as the same failure value.
    catch_unwind(AssertUnwindSafe(|| {
        let Some(audit) = (unsafe { audit.as_mut() }) else {
            return 0;
        };
        *audit = TapAudit::default();
        if a.is_null() || b.is_null() || ptr::eq(a, b) || !(1..=32_000_000).contains(&samples) {
            return 0;
        }
        let (Some(s), Some(owner)) = (unsafe { s.as_mut() }, unsafe { owner.as_mut() }) else {
            return 0;
        };
        unsafe {
            s.conclude(
                owner,
                slice::from_raw_parts(a, samples),
                slice::from_raw_parts(b, samples),
                first,
                end,
                audit,
            )
        }
        .unwrap_or(0)
    }))
    .unwrap_or(0)
}

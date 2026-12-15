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

/// Extended qualification receipt; never pass it to the legacy four-word ABI.
#[derive(Default, Debug)]
#[repr(C)]
pub struct TinyTapAudit {
    pub taps: TapAudit,
    pub tiny_flush_count: u64,
    pub tiny_flush_first_frame: u64,
    pub tiny_flush_first_channel: u64,
}

const TINY_REFERENCE_LIMIT_BITS: u32 = 1.0e-15_f32.to_bits();

impl TinyTapAudit {
    pub(super) fn compare(
        &mut self,
        a: &[f32],
        b: &[f32],
        reference: &[f32],
        channels: usize,
        start: usize,
        count_tiny_flush: bool,
    ) -> Option<()> {
        self.taps.state = 1;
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
            let reference_magnitude = y & 0x7fff_ffff;
            if x << 1 == 0 && reference_magnitude == 0 {
                self.taps.zero_sign_changes += 1;
            } else if count_tiny_flush
                && x << 1 == 0
                && (1..=TINY_REFERENCE_LIMIT_BITS).contains(&reference_magnitude)
            {
                if self.tiny_flush_count == 0 {
                    let index = offset + i;
                    self.tiny_flush_first_frame = (index / channels) as u64;
                    self.tiny_flush_first_channel = (index % channels) as u64;
                }
                self.tiny_flush_count += 1;
            } else if mismatch.is_none() {
                mismatch = Some(offset + i);
            }
        }
        if let Some(index) = leak.or(mismatch) {
            self.taps.state = if leak.is_some() { 2 } else { 3 };
            self.taps.frame = (index / channels) as u64;
            self.taps.channel = (index % channels) as u64;
            return None;
        }
        self.taps.state = 4;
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
    let Some(audit) = (unsafe { audit.as_mut() }) else {
        return 0;
    };
    let mut extended = TinyTapAudit::default();
    let result =
        unsafe { conclude_audited(s, owner, a, b, samples, first, end, &mut extended, false) };
    *audit = extended.taps;
    result
}

/// # Safety
/// Same live ownership and disjoint inputs as kirin_u07q_conclude_with_audit.
/// The output points to a complete TinyTapAudit, not a legacy TapAudit.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_conclude_with_tiny_audit(
    s: *mut Session,
    owner: *mut KirinSignalTrialOwner,
    a: *const f32,
    b: *const f32,
    samples: usize,
    first: i64,
    end: i64,
    audit: *mut TinyTapAudit,
) -> u8 {
    let Some(audit) = (unsafe { audit.as_mut() }) else {
        return 0;
    };
    *audit = TinyTapAudit::default();
    unsafe { conclude_audited(s, owner, a, b, samples, first, end, audit, true) }
}

unsafe fn conclude_audited(
    s: *mut Session,
    owner: *mut KirinSignalTrialOwner,
    a: *const f32,
    b: *const f32,
    samples: usize,
    first: i64,
    end: i64,
    audit: &mut TinyTapAudit,
    count_tiny_flush: bool,
) -> u8 {
    // A panic must not cross the C ABI; it reads as the same failure value.
    catch_unwind(AssertUnwindSafe(|| {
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
                count_tiny_flush,
            )
        }
        .unwrap_or(0)
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tiny_flush_uses_the_positive_f32_bit_boundary_for_both_signs() {
        let bits = 1.0e-15_f32.to_bits();
        assert_eq!(TINY_REFERENCE_LIMIT_BITS, bits);
        // A test oracle enumerated independently of the production predicate.
        let expected = [
            (1, true),           // least positive subnormal
            (0x007f_ffff, true), // greatest positive subnormal
            (f32::MIN_POSITIVE.to_bits(), true),
            (bits - 1, true),
            (bits, true),
            (bits + 1, false),
            (0.001f32.to_bits(), false),
            (f32::INFINITY.to_bits(), false),
            (f32::NAN.to_bits(), false),
        ];
        for (value, allow) in expected {
            for reference_sign in [0, 0x8000_0000] {
                for actual in [0.0f32, -0.0] {
                    for extended in [true, false] {
                        let ref_sample = f32::from_bits(value | reference_sign);
                        let mut audit = TinyTapAudit::default();
                        let good = extended && allow;
                        assert_eq!(
                            audit.compare(&[actual], &[0.], &[ref_sample], 1, 0, extended),
                            good.then_some(()),
                            "actual={} reference={} extended={extended}",
                            actual.to_bits(),
                            ref_sample.to_bits(),
                        );
                        assert_eq!(audit.taps.state, if good { 4 } else { 3 });
                        assert_eq!(audit.tiny_flush_count, u64::from(good));
                        assert_eq!(audit.taps.zero_sign_changes, 0);
                        assert_eq!(
                            (audit.tiny_flush_first_frame, audit.tiny_flush_first_channel),
                            (0, 0)
                        );
                    }
                }
            }
        }
    }

    #[test]
    fn nonzero_and_nonfinite_a_do_not_gain_a_tolerance() {
        let smallest = f32::from_bits(1);
        let near = 1.0e-16f32;
        for (actual, expected, matches) in [
            (smallest, 0., false),
            (-smallest, -0., false),
            (smallest, smallest, true),
            (smallest, -smallest, false),
            (near, near, true),
            (f32::from_bits(near.to_bits() + 1), near, false),
            (near, 0., false),
            (near, -near, false),
            (f32::NAN, 0., false),
            (f32::NAN, f32::NAN, false),
            (f32::INFINITY, f32::INFINITY, false),
            (f32::NEG_INFINITY, near, false),
        ] {
            let mut audit = TinyTapAudit::default();
            assert_eq!(
                audit.compare(&[actual], &[0.], &[expected], 1, 0, true),
                matches.then_some(()),
            );
            assert_eq!(audit.tiny_flush_count, 0);
            assert_eq!(audit.taps.zero_sign_changes, 0);
        }
    }

    #[test]
    fn counts_stereo_points_without_replacing_b_or_the_first_real_mismatch() {
        let tiny = 1.0e-16f32;
        let sample = [0.37, 0.37, tiny, -0., 0., -0., -0., 0., 0.2, 0.2];
        let expected = [tiny, -tiny, 0., 0.2]; // one frame of leading context
        for b_bad in [
            None,
            Some(1.0e-7),
            Some(-1.0e-7),
            Some(f32::NAN),
            Some(f32::INFINITY),
        ] {
            for a_bad in [false, true] {
                let mut a = sample;
                let mut b = [1.0e-10; 10]; // valid, nonzero B below its existing limit
                if let Some(fail) = b_bad {
                    b[1] = fail; // failure in leading context still has precedence
                }
                if a_bad {
                    a[2] = 1.0e-25; // nonzero mismatch BEFORE the first allowed point
                }
                let mut audit = TinyTapAudit::default();
                let good = !a_bad && b_bad.is_none();
                assert_eq!(
                    audit.compare(&a, &b, &expected, 2, 1, true),
                    good.then_some(())
                );
                assert_eq!(audit.tiny_flush_count, 3);
                assert_eq!(
                    (audit.tiny_flush_first_frame, audit.tiny_flush_first_channel),
                    (1, 1)
                );
                assert_eq!(audit.taps.zero_sign_changes, 1);
                let observed = (audit.taps.state, audit.taps.frame, audit.taps.channel);
                assert_eq!(
                    observed,
                    if b_bad.is_some() {
                        (2, 0, 1)
                    } else if a_bad {
                        (3, 1, 0)
                    } else {
                        (4, 0, 0)
                    }
                );
            }
        }
        let mut audit = TinyTapAudit::default();
        assert_eq!(
            audit.compare(&[tiny, 0.], &[0., 0.], &[tiny], 2, 0, true),
            Some(())
        );
        assert_eq!(audit.tiny_flush_count, 1);
        assert_eq!(
            (audit.tiny_flush_first_frame, audit.tiny_flush_first_channel),
            (0, 1)
        );
    }
}

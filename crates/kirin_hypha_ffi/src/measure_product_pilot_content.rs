//! Additional content receipt for the first stopped-pair measurement pilot.
//! Called only by the non-realtime, already-authorized POST owner.
//! It cannot qualify a host, release a mute or start a measurement.

const LEADING_CORRELATION: f64 = 0.60;

/// VST3 on both platforms and native Mac AU share the content check.
pub(super) const fn uses_leading_marker(wrapper: u8, macos: bool) -> bool {
    wrapper == 2 || (wrapper == 1 && macos)
}

/// Check an early, separate aperture from the PRE's actual emitted table,
/// at the destination selected by the existing main correlation search.
/// A remaining copy of only the centre is not proof of the leading marker:
/// it scores at most 0.42 here, a whole marker behind crossovers and low cuts
/// at least 0.69. Their low frequencies arrive up to 5 ms after the main match.
pub(super) fn confirms_leading_marker(
    mark: &[f32],
    capture: &[f32],
    channels: usize,
    side: usize,
    pre_offset: usize,
    bin: usize,
    rate: u32,
) -> bool {
    if !(1..=2).contains(&channels) || side >= channels || !capture.len().is_multiple_of(channels) {
        return false;
    }
    let from = mark.len() / 16;
    let Some(leading) = mark.get(from..mark.len() / 4) else {
        return false;
    };
    if leading.len() < 128 {
        return false;
    }
    // Another lag is allowed for the independent verification only;
    // the lag used for the measurement is the original measured winning bin.
    (bin.saturating_sub(2)..=bin.saturating_add(rate as usize / 200)).any(|lag| {
        let Some((start, stop)) = pre_offset
            .checked_add(from)
            .and_then(|s| s.checked_add(lag))
            .and_then(|s| {
                Some((
                    s.checked_mul(channels)?,
                    s.checked_add(leading.len())?.checked_mul(channels)?,
                ))
            })
        else {
            return false;
        };
        let Some(current) = capture.get(start..stop) else {
            return false;
        };
        let (mut dot, mut reference, mut observed) = (0.0, 0.0, 0.0);
        for (r, block) in leading.iter().copied().zip(current.chunks_exact(channels)) {
            let (a, z) = (f64::from(r), f64::from(block[side]));
            if !a.is_finite() || !z.is_finite() {
                return false;
            }
            dot += a * z;
            reference += a * a;
            observed += z * z;
        }
        reference > f64::EPSILON
            && observed > f64::EPSILON
            && dot.abs() >= LEADING_CORRELATION * (reference * observed).sqrt()
    })
}

#[cfg(test)]
mod tests {
    use super::{confirms_leading_marker, uses_leading_marker};

    #[test]
    fn same_content_check_for_cubase_studio_reaper_vst3_and_mac_logic_studio_au() {
        for os in [false, true] {
            assert!(uses_leading_marker(2, os));
            assert_eq!(uses_leading_marker(1, os), os);
            assert!(!uses_leading_marker(3, os));
            assert!(!uses_leading_marker(0, os));
        }
    }
    fn pilot() -> Vec<f32> {
        (0..9_600)
            .map(|i| {
                let t = f64::from(i) / 48_000.0;
                let k = (216.0_f64).ln() / 0.2;
                (0.001 * (std::f64::consts::TAU * 100.0 * (k * t).exp_m1() / k).sin()) as f32
            })
            .collect()
    }

    #[test]
    fn zero_and_nonzero_delay_on_each_current_lane() {
        let w = pilot();
        for c in [1, 2] {
            for d in [0, 1, 512, 4096] {
                let start = 131;
                let mut out = vec![0.0; c * (w.len() + start + d + 1)];
                for (i, sample) in w.iter().enumerate() {
                    for lane in 0..c {
                        out[c * (start + d + i) + lane] = *sample * -(lane as f32 + 1.0);
                    }
                }
                for i in 0..c {
                    assert!(confirms_leading_marker(&w, &out, c, i, start, d, 48_000));
                }
            }
        }
    }

    /// An EQ's phase lead puts the return a few samples ahead, and the delay
    /// search then names bin 0.
    #[test]
    fn a_return_a_few_samples_ahead_of_bin_zero_is_still_confirmed() {
        let w = pilot();
        let start = 64;
        let mut out = vec![0.0; w.len() + start + 1];
        out[start - 12..start - 12 + w.len()].copy_from_slice(&w);
        assert!(confirms_leading_marker(&w, &out, 1, 0, start, 0, 192_000));
    }

    #[test]
    fn detached_current_lanes_and_strong_unrelated_audio_refuse() {
        let w = pilot();
        let start = 64 + 4096;
        let mut out = vec![0.0; 2 * (w.len() + start + 1)];
        // One current lane; the other has only a centre copy and a loud unrelated signal.
        for (i, sample) in w.iter().enumerate() {
            out[2 * (start + i)] = *sample;
            out[2 * (start + i) + 1] = if (w.len() / 4..w.len() * 3 / 4).contains(&i) {
                *sample
            } else {
                ((i as f32) * 2.443).cos() * 0.04
            };
        }
        assert!(confirms_leading_marker(&w, &out, 2, 0, 64, 4096, 48_000));
        assert!(!confirms_leading_marker(&w, &out, 2, 1, 64, 4096, 48_000));
        out[2 * (start + w.len() / 8)] = f32::NAN;
        assert!(!confirms_leading_marker(&w, &out, 2, 0, 64, 4096, 48_000));
        assert!(!confirms_leading_marker(
            &w,
            &out,
            2,
            0,
            usize::MAX,
            4096,
            48_000
        ));
        assert!(!confirms_leading_marker(
            &w,
            &out[..256],
            2,
            0,
            64,
            4096,
            48_000
        ));
    }
}

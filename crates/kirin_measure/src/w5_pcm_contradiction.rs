//! Optional counter-proof based on actual Meter-consumed samples. No offset is ever returned
//! to a renderer or used to select a comparison point, and an altered waveform is not a veto.
const MAX_SAMPLES: usize = 192_000 * 3 * 2;
const MIN_RMS: f64 = 3.0e-4;
const RELATIVE_PRECISION: f64 = 8.0 * f32::EPSILON as f64;

/// PRE includes one independently observed whole frame before and after the POST-sized window.
/// Shape or missing observation is unknown, never reported as "no contradiction".
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) enum PcmContradiction {
    Unavailable,
    NoContradiction,
    VerifiedDifferentOffset,
}

fn scaled_copy(pre: &[f32], post: &[f32], allow_inverted: bool) -> bool {
    let mut pre_energy = 0.0;
    let mut post_energy = 0.0;
    let mut cross = 0.0;
    for (&a, &b) in pre.iter().zip(post) {
        let (a, b) = (f64::from(a), f64::from(b));
        if !a.is_finite() || !b.is_finite() {
            return false;
        }
        pre_energy += a * a;
        post_energy += b * b;
        cross += a * b;
    }
    let minimum = post.len() as f64 * MIN_RMS * MIN_RMS;
    if pre_energy < minimum || post_energy < minimum {
        return false;
    }
    let gain = cross / pre_energy;
    if !gain.is_finite() || gain == 0.0 || (!allow_inverted && gain < 0.0) {
        return false;
    }
    let error = pre
        .iter()
        .zip(post)
        .map(|(&a, &b)| (f64::from(b) - gain * f64::from(a)).powi(2))
        .sum::<f64>();
    error <= RELATIVE_PRECISION.powi(2) * post_energy
}

/// Mirrors the full-window normalized constant-gain residual used by LiveCompareOffset.
/// Search only the independently observed neighboring offsets. No speculative correlation,
/// partial windows, or moving the certified host position to an observed alternative.
pub(crate) fn check(pre_with_neighbors: &[f32], post: &[f32], channels: usize) -> PcmContradiction {
    if !(1..=2).contains(&channels)
        || !post.len().is_multiple_of(channels)
        || post.len() < 1024 * channels
        || post.len() > MAX_SAMPLES
        || pre_with_neighbors.len() != post.len() + 2 * channels
        || pre_with_neighbors
            .iter()
            .chain(post)
            .any(|v| !v.is_finite())
    {
        return PcmContradiction::Unavailable;
    }
    let matches = |f| {
        let start = f * channels;
        scaled_copy(&pre_with_neighbors[start..start + post.len()], post, f == 1)
    };
    if matches(1) || matches(0) == matches(2) {
        PcmContradiction::NoContradiction // true same-address match, ambiguous periodic match, or a nonlinear FX
    } else {
        PcmContradiction::VerifiedDifferentOffset
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn w5_reaper_linear_one_sample_physical_fifo_is_a_pcm_contradiction() {
        let size = 19_200 * 2;
        let mut rng = 0xf00d_a111_u32;
        let pre: Vec<f32> = (0..size + 4)
            .map(|i| {
                rng = rng.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                if i < 128 {
                    0.0
                } else {
                    (rng >> 10) as f32 / 4_194_304.0 - 0.5
                }
            })
            .collect();
        for gain in [1.0, 0.5] {
            let nominal: Vec<_> = pre[2..size + 2].iter().map(|x| gain * x).collect();
            let physical_fifo_one_longer: Vec<_> = pre[..size].iter().map(|x| gain * x).collect();
            assert_eq!(check(&pre, &nominal, 2), PcmContradiction::NoContradiction);
            assert_eq!(
                check(&pre, &physical_fifo_one_longer, 2),
                PcmContradiction::VerifiedDifferentOffset
            );
        }
        let limiter: Vec<_> = pre[2..size + 2]
            .iter()
            .map(|x| x.clamp(-0.1, 0.1))
            .collect();
        assert_eq!(check(&pre, &limiter, 2), PcmContradiction::NoContradiction);
        assert_eq!(
            check(&pre[..size], &limiter, 2),
            PcmContradiction::Unavailable
        );
        let repeated = vec![0.125; size + 4];
        assert_eq!(
            check(&repeated, &repeated[2..size + 2], 2),
            PcmContradiction::NoContradiction
        );
    }
}

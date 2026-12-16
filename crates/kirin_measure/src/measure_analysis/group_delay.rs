//! Non-RT group delay on a proven impulse response, without phase unwrapping.
use rustfft::{num_complex::Complex64, FftPlanner};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct GroupDelayBin {
    pub frequency_hz: f64,
    /// Raw group delay on this impulse's time grid, in samples.
    pub delay_samples: Option<f64>,
}

/// Compute Re{FFT(n h[n]) / FFT(h[n])}. The owner proves the capture's
/// synchronization, impulse provenance, complete support and excited band.
/// The noise floor is a verified normalized FFT amplitude in the same units.
/// Frequencies within 20 dB of that floor remain unavailable. No delay is
/// subtracted, and no interpolation is used to bridge missing bins.
pub fn impulse_group_delay(
    impulse: &[f32],
    sample_rate_hz: u32,
    qualified_band_hz: [f64; 2],
    fft_amplitude_floor: f64,
) -> Option<Vec<GroupDelayBin>> {
    impulse_group_delay_inner(
        impulse,
        sample_rate_hz,
        qualified_band_hz,
        fft_amplitude_floor,
    )
}

// Do not round a double-precision deconvolution through f32 before forming
// the time-weighted transform. Keep the host-facing f32 API unchanged.
pub(crate) fn impulse_group_delay_inner<T: Copy + Into<f64>>(
    impulse: &[T],
    sample_rate_hz: u32,
    qualified_band_hz: [f64; 2],
    fft_amplitude_floor: f64,
) -> Option<Vec<GroupDelayBin>> {
    let n = impulse.len();
    let [low, high] = qualified_band_hz;
    let rate = f64::from(sample_rate_hz);
    let cutoff = 10.0 * fft_amplitude_floor;
    if !(8_000..=384_000).contains(&sample_rate_hz)
        || !(32..=1 << 18).contains(&n)
        || !(0.0..high).contains(&low)
        || !(low..=rate * 0.5).contains(&high)
        || !cutoff.is_finite()
        || cutoff <= 0.0
        || impulse.iter().any(|&v| !Into::<f64>::into(v).is_finite())
    {
        return None;
    }
    let mut h = Vec::with_capacity(n);
    let mut nh = Vec::with_capacity(n);
    for (i, &v) in impulse.iter().enumerate() {
        let v: f64 = v.into();
        h.push(Complex64::new(v, 0.0));
        nh.push(Complex64::new(i as f64 * v, 0.0));
    }
    let fft = FftPlanner::new().plan_fft_forward(n);
    let mut scratch = vec![Complex64::default(); fft.get_inplace_scratch_len()];
    fft.process_with_scratch(&mut h, &mut scratch);
    fft.process_with_scratch(&mut nh, &mut scratch);
    Some(
        (0..=n / 2)
            .map(|i| {
                let frequency_hz = i as f64 * rate / n as f64;
                let supported =
                    (low..=high).contains(&frequency_hz) && h[i].norm() / n as f64 > cutoff;
                let delay_samples = supported
                    .then(|| (nh[i] / h[i]).re)
                    .filter(|v| v.is_finite());
                GroupDelayBin {
                    frequency_hz,
                    delay_samples,
                }
            })
            .collect(),
    )
}

//! Non-realtime SOUND analysis for a caller-proven aligned PRE/POST window.
//! No I/O, capture, gain application to the host, or fabricated empty-band value.
use ebur128::{EbuR128, Mode};
use rustfft::{num_complex::Complex64, FftPlanner};
use std::f64::consts::TAU;

const SIZE: usize = 2048;
const HOP: usize = 512;
const BANDS: usize = 7;
const EDGES_HZ: [f64; BANDS - 1] = [200.0, 400.0, 800.0, 1600.0, 3200.0, 6400.0];

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ContrastRange {
    pub p10_db: f64,
    pub median_db: f64,
    pub p90_db: f64,
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ContrastBand {
    pub pre: ContrastRange,
    pub post: ContrastRange,
    pub delta: ContrastRange,
}

fn integrated(samples: &[f32], rate: u32, channels: u32) -> Option<f64> {
    let mut meter = EbuR128::new(channels, rate, Mode::I).ok()?;
    meter.add_frames_f32(samples).ok()?;
    meter.loudness_global().ok().filter(|n| n.is_finite())
}

fn range(points: &mut [f64]) -> Option<ContrastRange> {
    if points.is_empty() {
        return None;
    }
    points.sort_unstable_by(f64::total_cmp);
    let nearest = |pct: usize| points[(points.len() * pct).div_ceil(100) - 1];
    Some(ContrastRange {
        p10_db: nearest(10),
        median_db: nearest(50),
        p90_db: nearest(90),
    })
}

fn band_extent(values: &mut [f64]) -> Option<f64> {
    if values.len() < 2 {
        return None;
    }
    let tails = values.len().div_ceil(50).min(values.len() / 2);
    values.sort_unstable_by(f64::total_cmp);
    let low = values[..tails].iter().sum::<f64>();
    let high = values[values.len() - tails..].iter().sum::<f64>();
    // Both tails have the same number of bins, so the mean ratio is the sum ratio.
    if low <= 0.0 || high < low || !high.is_finite() {
        return None;
    }
    let db = 10.0 * (high.log10() - low.log10());
    db.is_finite().then_some(db)
}

/// Equal-length mono or stereo samples with the existing caller's common capture
/// clock and alignment. That authority is not inferred from length, LUFS, or FFT.
/// Delta percentiles are from same-frame POST−PRE, not differences of percentiles.
pub fn spectral_contrast(
    pre: &[f32],
    post: &[f32],
    sample_rate: u32,
    channels: usize,
) -> Option<[Option<ContrastBand>; BANDS]> {
    if !(8_000..=384_000).contains(&sample_rate)
        || !(1..=2).contains(&channels)
        || pre.len() != post.len()
        || !pre.len().is_multiple_of(channels)
        || pre.len() / channels < SIZE
        || pre.len() / channels > sample_rate as usize * 6
        || pre.iter().chain(post).any(|v| !v.is_finite())
    {
        return None;
    }
    let pre_lufs = integrated(pre, sample_rate, channels as u32)?;
    let post_lufs = integrated(post, sample_rate, channels as u32)?;
    // Scale the louder side down to the quieter side. No clipping and no host write.
    let target = pre_lufs.min(post_lufs);
    let gains = [pre_lufs, post_lufs].map(|lufs| 10.0_f64.powf((target - lufs) / 20.0));
    let bins: Vec<_> = (0..=SIZE / 2)
        .map(|k| {
            let hz = k as f64 * f64::from(sample_rate) / SIZE as f64;
            EDGES_HZ.partition_point(|edge| *edge <= hz)
        })
        .collect();
    let window: Vec<_> = (0..SIZE)
        .map(|i| (1.0 - (TAU * i as f64 / (SIZE - 1) as f64).cos()) * 0.5)
        .collect();
    let mut planner = FftPlanner::<f64>::new();
    let fft = planner.plan_fft_forward(SIZE);
    let mut input = vec![Complex64::default(); SIZE];
    let mut scratch = vec![Complex64::default(); fft.get_inplace_scratch_len()];
    let mut power = vec![0.0; SIZE / 2 + 1];
    let mut bands: [Vec<f64>; BANDS] =
        std::array::from_fn(|k| Vec::with_capacity(bins.iter().filter(|&&b| b == k).count()));
    let mut samples: [[Vec<f64>; 3]; BANDS] =
        std::array::from_fn(|_| std::array::from_fn(|_| Vec::new()));
    let mut analyze_frame = |source: &[f32], start: usize, gain: f64| -> [Option<f64>; BANDS] {
        power.fill(0.0);
        for channel in 0..channels {
            for (i, (slot, hann)) in input.iter_mut().zip(&window).enumerate() {
                *slot = Complex64::new(
                    f64::from(source[(start + i) * channels + channel]) * hann * gain,
                    0.0,
                );
            }
            fft.process_with_scratch(&mut input, &mut scratch);
            for (acc, bin) in power.iter_mut().zip(&input) {
                *acc += bin.norm_sqr();
            }
        }
        for band in &mut bands {
            band.clear();
        }
        for (&band, &value) in bins.iter().zip(&power) {
            bands[band].push(value);
        }
        std::array::from_fn(|i| band_extent(&mut bands[i]))
    };
    for start in (0..=pre.len() / channels - SIZE).step_by(HOP) {
        let p = analyze_frame(pre, start, gains[0]);
        let q = analyze_frame(post, start, gains[1]);
        for k in 0..BANDS {
            if let (Some(a), Some(b)) = (p[k], q[k]) {
                samples[k][0].push(a);
                samples[k][1].push(b);
                samples[k][2].push(b - a);
            }
        }
    }
    Some(std::array::from_fn(|k| {
        Some(ContrastBand {
            pre: range(&mut samples[k][0])?,
            post: range(&mut samples[k][1])?,
            delta: range(&mut samples[k][2])?,
        })
    }))
}

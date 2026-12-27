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
    if !crate::engine::metric_rate_supported(rate, crate::engine::RateMetric::Loudness) {
        return None;
    }
    let mut meter = EbuR128::new(channels, rate, Mode::I).ok()?;
    meter.add_frames_f32(samples).ok()?;
    meter.loudness_global().ok().filter(|n| n.is_finite())
}

fn range(points: &mut [f64]) -> Option<ContrastRange> {
    if points.is_empty() {
        return None;
    }
    // Pick the same nearest ranks without sorting the unasked middle values.
    // Repeated ranks on short captures intentionally select the same point.
    let rank = |pct: usize| (points.len() * pct).div_ceil(100) - 1;
    let (p10, median, p90) = (rank(10), rank(50), rank(90));
    let (lower, value, upper) = points.select_nth_unstable_by(median, f64::total_cmp);
    let median_db = *value;
    let p10_db = if p10 == median {
        median_db
    } else {
        *lower.select_nth_unstable_by(p10, f64::total_cmp).1
    };
    let p90_db = if p90 == median {
        median_db
    } else {
        *upper
            .select_nth_unstable_by(p90 - median - 1, f64::total_cmp)
            .1
    };
    Some(ContrastRange {
        p10_db,
        median_db,
        p90_db,
    })
}

fn band_extent(values: &mut [f64]) -> Option<f64> {
    if values.len() < 2 {
        return None;
    }
    let tails = values.len().div_ceil(50).min(values.len() / 2);
    // Only the lowest/highest 2% enter the metric. Partition the middle away
    // without sorting it, then keep the original summation order in each tail.
    values.select_nth_unstable_by(tails, f64::total_cmp);
    let (low, rest) = values.split_at_mut(tails);
    let high_start = rest.len() - tails;
    rest.select_nth_unstable_by(high_start, f64::total_cmp);
    let high = &mut rest[high_start..];
    low.sort_unstable_by(f64::total_cmp);
    high.sort_unstable_by(f64::total_cmp);
    let low = low.iter().sum::<f64>();
    let high = high.iter().sum::<f64>();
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
    // A verified identical PRE/POST observation (e.g. bypass) needs
    // only one analysis. Never infer identity from a level or a hash alone.
    let identical = pre == post;
    let pre_lufs = integrated(pre, sample_rate, channels as u32)?;
    let post_lufs = if identical {
        pre_lufs
    } else {
        integrated(post, sample_rate, channels as u32)?
    };
    // Scale the louder side down to the quieter side. No clipping and no host write.
    let target = pre_lufs.min(post_lufs);
    let gains = [pre_lufs, post_lufs].map(|lufs| 10.0_f64.powf((target - lufs) / 20.0));
    // DC offset is not audible band contrast. Omit the DC bin, including
    // from the number of bins available at a high sample rate.
    let bins: Vec<_> = (1..=SIZE / 2)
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
    let mut power = vec![0.0; SIZE / 2];
    let mut bands: [Vec<f64>; BANDS] =
        std::array::from_fn(|k| Vec::with_capacity(bins.iter().filter(|&&b| b == k).count()));
    let mut samples: [[Vec<f64>; 3]; BANDS] =
        std::array::from_fn(|_| std::array::from_fn(|_| Vec::new()));
    let mut analyze_frame = |source: &[f32], start: usize, gain: f64| -> [Option<f64>; BANDS] {
        power.fill(0.0);
        for channel in 0..channels {
            // Center before applying Hann; otherwise a steady offset spreads
            // into the neighboring audible bin even after removing bin 0.
            let mean = (0..SIZE)
                .map(|i| f64::from(source[(start + i) * channels + channel]))
                .sum::<f64>()
                / SIZE as f64;
            for (i, (slot, hann)) in input.iter_mut().zip(&window).enumerate() {
                *slot = Complex64::new(
                    (f64::from(source[(start + i) * channels + channel]) - mean) * hann * gain,
                    0.0,
                );
            }
            fft.process_with_scratch(&mut input, &mut scratch);
            for (acc, bin) in power.iter_mut().zip(&input[1..=SIZE / 2]) {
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
        let q = if identical {
            p
        } else {
            analyze_frame(post, start, gains[1])
        };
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

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LoudnessShare {
    pub pre_percent: [Option<f64>; BANDS],
    pub post_percent: [Option<f64>; BANDS],
    pub delta_percentage_points: [Option<f64>; BANDS],
}

/// Same physical bands as spectral contrast. After separating each band,
/// sum ungated block energies from the existing BS.1770 K-weighted meter.
pub fn loudness_share(
    pre: &[f32],
    post: &[f32],
    rate: u32,
    channels: usize,
) -> Option<LoudnessShare> {
    if !(8000..=384_000).contains(&rate)
        || !crate::engine::metric_rate_supported(rate, crate::engine::RateMetric::Loudness)
        || !(1..=2).contains(&channels)
        || pre.len() != post.len()
        || !pre.len().is_multiple_of(channels)
        || !(rate as usize / 10..=rate as usize * 6).contains(&(pre.len() / channels))
        || pre.iter().chain(post).any(|n| !n.is_finite())
    {
        return None;
    }
    let pre_percent = weighted_shares(pre, rate, channels)?;
    let post_percent = if pre == post {
        pre_percent
    } else {
        weighted_shares(post, rate, channels)?
    };
    Some(LoudnessShare {
        pre_percent,
        post_percent,
        delta_percentage_points: std::array::from_fn(|k| Some(post_percent[k]? - pre_percent[k]?)),
    })
}

fn weighted_shares(samples: &[f32], rate: u32, channels: usize) -> Option<[Option<f64>; BANDS]> {
    let frames = samples.len() / channels;
    // Center each entire observation before edge padding and Hann. An
    // unremoved steady offset at the capture edges otherwise leaks into
    // non-DC bands and survives K-weighting as an artificial transient.
    let mut mean = [0.0; 2];
    for frame in samples.chunks_exact(channels) {
        for (sum, &sample) in mean.iter_mut().zip(frame) {
            *sum += f64::from(sample);
        }
    }
    mean.iter_mut().for_each(|sum| *sum /= frames as f64);
    let hop_window: Vec<_> = (0..SIZE)
        .map(|i| (1.0 - (TAU * i as f64 / (SIZE - 1) as f64).cos()) * 0.5)
        .collect();
    let weight: [f64; HOP] =
        std::array::from_fn(|i| (i..SIZE).step_by(HOP).map(|k| hop_window[k].powi(2)).sum());
    // Index the same positive and mirrored negative bins once. Neither
    // membership tests for every inverse FFT nor nonexistent bands are needed.
    let mut band_bins: [Vec<usize>; BANDS] = std::array::from_fn(|_| Vec::new());
    for k in 1..SIZE {
        let hz = k.min(SIZE - k) as f64 * f64::from(rate) / SIZE as f64;
        band_bins[EDGES_HZ.partition_point(|edge| *edge <= hz)].push(k);
    }
    let present = band_bins.each_ref().map(|bins| !bins.is_empty());
    let mut planner = FftPlanner::<f64>::new();
    let forward = planner.plan_fft_forward(SIZE);
    let inverse = planner.plan_fft_inverse(SIZE);
    let mut scratch = vec![
        Complex64::default();
        forward
            .get_inplace_scratch_len()
            .max(inverse.get_inplace_scratch_len())
    ];
    let mut spectrum = vec![Complex64::default(); SIZE];
    let mut isolated = vec![Complex64::default(); SIZE];
    let mut overlap: [Vec<f64>; BANDS] = std::array::from_fn(|band| {
        if present[band] {
            vec![0.0; SIZE * channels]
        } else {
            Vec::new()
        }
    });
    // An absent band has no observation or meter. In particular, the
    // lowest sample rates must not depend on a silence-window report for
    // bands above Nyquist that were never isolated in this run.
    let mut meters: Vec<_> = present
        .into_iter()
        .map(|available| {
            if available {
                EbuR128::new(channels as u32, rate, Mode::M).map(Some)
            } else {
                Ok(None)
            }
        })
        .collect::<Result<_, _>>()
        .ok()?;
    let mut sums = [0.0; BANDS];
    let aperture = rate as usize / 10;
    let mut filled = 0;
    for start in (-(SIZE as isize - HOP as isize)..frames as isize).step_by(HOP) {
        for ch in 0..channels {
            for (i, slot) in spectrum.iter_mut().enumerate() {
                let at = start + i as isize;
                let sample = if (0..frames as isize).contains(&at) {
                    f64::from(samples[at as usize * channels + ch]) - mean[ch]
                } else {
                    0.0
                };
                *slot = Complex64::new(sample * hop_window[i], 0.0);
            }
            forward.process_with_scratch(&mut spectrum, &mut scratch);
            for (bins, target) in band_bins.iter().zip(&mut overlap) {
                if bins.is_empty() {
                    continue;
                }
                isolated.fill(Complex64::default());
                for &i in bins {
                    isolated[i] = spectrum[i];
                }
                inverse.process_with_scratch(&mut isolated, &mut scratch);
                for i in 0..SIZE {
                    target[i * channels + ch] += isolated[i].re * hop_window[i] / SIZE as f64;
                }
            }
        }
        if start >= 0 {
            let count = HOP.min(frames - start as usize);
            let mut offset = 0;
            for (i, gain) in weight.iter().enumerate().take(count) {
                for band in overlap.iter_mut().filter(|band| !band.is_empty()) {
                    for channel in 0..channels {
                        band[i * channels + channel] /= *gain;
                    }
                }
            }
            while offset < count {
                let n = (aperture - filled).min(count - offset);
                for (meter, band) in meters.iter_mut().zip(&overlap) {
                    if let Some(meter) = meter {
                        meter
                            .add_frames_f64(&band[offset * channels..(offset + n) * channels])
                            .ok()?;
                    }
                }
                offset += n;
                filled += n;
                if filled == aperture {
                    for (meter, sum) in meters.iter().zip(&mut sums) {
                        if let Some(meter) = meter {
                            *sum += aperture as f64 * read_weighted_energy(meter, 100)?;
                        }
                    }
                    filled = 0;
                }
            }
        }
        for band in overlap.iter_mut().filter(|band| !band.is_empty()) {
            band.copy_within(HOP * channels.., 0);
            band[(SIZE - HOP) * channels..].fill(0.0);
        }
    }
    // All bands use the same complete millisecond tail; a sub-ms remainder
    // is excluded instead of padding the measured span.
    let tail_ms = (filled * 1000 / rate as usize) as u32;
    if tail_ms > 0 {
        let tail_frames = tail_ms as usize * rate as usize / 1000;
        for (meter, sum) in meters.iter().zip(&mut sums) {
            if let Some(meter) = meter {
                *sum += tail_frames as f64 * read_weighted_energy(meter, tail_ms)?;
            }
        }
    }
    let total: f64 = sums.iter().sum();
    if !total.is_finite() || total <= 0.0 {
        return None;
    }
    Some(std::array::from_fn(|i| {
        present[i].then_some(100.0 * sums[i] / total)
    }))
}

fn read_weighted_energy(meter: &EbuR128, ms: u32) -> Option<f64> {
    let lufs = meter.loudness_window(ms).ok()?;
    if lufs == f64::NEG_INFINITY {
        return Some(0.0);
    }
    // Common LUFS offset cancels in the normalized band share.
    let scaled = 10.0_f64.powf(lufs / 10.0);
    scaled.is_finite().then_some(scaled)
}

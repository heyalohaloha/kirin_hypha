//! 帯域の値の読み出し。LOW は中心の dB の補間と Hann の裾の床、FULL は FFT の点の平均か間の値。
use super::{BandPlan, SpectrumLayout, SPECTRUM_BAND_COUNT};
use crate::log_bands::log_band_edges;
pub(super) fn read_full(
    power: &[f32],
    bands: &[BandPlan],
    floor_power: f32,
) -> [f32; SPECTRUM_BAND_COUNT] {
    std::array::from_fn(|index| {
        let power = match bands[index] {
            BandPlan::Interpolate { lower, upper, mix } => {
                power[lower] * (1.0 - mix) + power[upper] * mix
            }
            BandPlan::Average { first, last } => {
                let values = &power[first..=last];
                values.iter().sum::<f32>() / values.len() as f32
            }
        };
        10.0 * power.max(floor_power).log10()
    })
}

pub(super) fn read(
    power: &[f32],
    layout: SpectrumLayout,
    floor_power: f32,
) -> [f32; SPECTRUM_BAND_COUNT] {
    let db = |i: usize| 10. * f64::from(power[i].max(floor_power)).log10();
    let step = f64::from(layout.bin_hz);
    let seconds = layout.aperture_samples as f64 / f64::from(layout.sample_rate);
    let centers: [f64; SPECTRUM_BAND_COUNT] = std::array::from_fn(|i| {
        let (lo, hi) = log_band_edges(i, SPECTRUM_BAND_COUNT, layout.min_hz, layout.max_hz);
        (f64::from(lo) * f64::from(hi)).sqrt()
    });
    let mut out = centers.map(|f| {
        let k = (f / step).floor() as usize;
        let u = f / step - k as f64;
        let [a, b, c, d] = [db(k - 1), db(k), db(k + 1), db(k + 2)];
        let v =
            b + 0.5 * u * (c - a + u * (2. * a - 5. * b + 4. * c - d + u * (3. * (b - c) + d - a)));
        v.clamp(b.min(c), b.max(c) + 1.5)
    });
    let stop = ((340. / step).ceil() as usize).min(power.len() - 2);
    for k in 1..=stop {
        let [a, b, c] = [db(k - 1), db(k), db(k + 1)];
        if !(a < b && b >= c) {
            continue;
        }
        let curvature = a - 2. * b + c;
        let offset = if curvature < 0. {
            0.5 * (a - c) / curvature
        } else {
            0.
        };
        let f = (k as f64 + offset) * step;
        if f > 340. {
            continue;
        }
        let level = b - 0.25 * (a - c) * offset;
        for (v, center) in out.iter_mut().zip(centers) {
            let d = (center - f).abs() * seconds;
            if d > 1.5 {
                *v = v.max(level - 20. * (std::f64::consts::PI * d * (d * d - 1.)).log10());
            }
        }
    }
    out.map(|v| v as f32)
}

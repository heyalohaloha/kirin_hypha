//! Reduced display-phase estimates. Never creates route or mute proof.
use rustfft::{num_complex::Complex, FftPlanner};

pub(super) struct PhaseFits {
    pub refine: Option<f64>,
    pub range: Option<[f64; 2]>,
    pub count: u8,
    pub held: bool,
}
/// How far the readings of one fraction of a sample may differ and still be said.
const FRACTION_APART: f64 = 0.05;
/// A fraction is said only where the path changes no size by more than this
/// (dB) between 200 Hz and 0.4 of the rate: an EQ turns the phase too, and the
/// readings then agree on a number that is not the added delay.
const FLAT_DB: f64 = 0.1;
/// `before` is the captured sample just ahead of `observed`, `fallback` the
/// fraction taken where the phase gives none.
pub(super) fn fit(
    reference: &[f32],
    observed: &[f32],
    before: f32,
    rate: u32,
    chosen: f64,
    fallback: f64,
) -> PhaseFits {
    let n = reference.len();
    let mut planner = FftPlanner::<f64>::new();
    let fft = planner.plan_fft_forward(n);
    let transform = |v: &[f32]| {
        let mut z: Vec<_> = v.iter().map(|&x| Complex::new(f64::from(x), 0.)).collect();
        fft.process(&mut z);
        z
    };
    let r = transform(reference);
    let c = transform(observed);
    // A hum below the bands reaches into the lowest one from the two ends of
    // the window: 50 Hz at -70 dBFS moved it by 2.4 samples at 176.4 kHz. The
    // step from one sample to the next weighs that hum down by its low
    // frequency, and turns the phase of both sides alike.
    let steps = |v: &[f32], mut last: f32| -> Vec<f32> {
        v.iter()
            .map(|&x| {
                let step = x - last;
                last = x;
                step
            })
            .collect()
    };
    let (rs, cs) = (
        transform(&steps(reference, 0.)),
        transform(&steps(observed, before)),
    );
    let peak = |v: &[Complex<f64>]| v[..n / 2].iter().map(|x| x.norm()).fold(0., f64::max);
    let (rp, cp) = (peak(&r), peak(&c));
    let line = |rs: &[Complex<f64>],
                cs: &[Complex<f64>],
                first: usize,
                last: usize,
                least: usize|
     -> Option<(f64, f64, f64, f64)> {
        let mut pts = Vec::new();
        let mut previous: Option<f64> = None;
        for k in first.max(1)..=last.min(n / 2 - 1) {
            let (a, b) = (r[k].norm(), c[k].norm());
            if a <= rp * 0.075 || b <= cp * 0.075 {
                continue;
            }
            let mut ph = (cs[k] * rs[k].conj()).arg();
            if let Some(p) = previous {
                ph = p + (ph - p).sin().atan2((ph - p).cos());
            }
            previous = Some(ph);
            pts.push((
                std::f64::consts::TAU * k as f64 / n as f64,
                ph,
                rs[k].norm() * cs[k].norm(),
            ));
        }
        if pts.len() < least {
            return None;
        }
        let weight = pts.iter().map(|x| x.2).sum::<f64>();
        let mx = pts.iter().map(|p| p.0 * p.2).sum::<f64>() / weight;
        let my = pts.iter().map(|p| p.1 * p.2).sum::<f64>() / weight;
        let den = pts.iter().map(|p| p.2 * (p.0 - mx).powi(2)).sum::<f64>();
        if den <= 0. {
            return None;
        }
        let slope = pts
            .iter()
            .map(|p| p.2 * (p.0 - mx) * (p.1 - my))
            .sum::<f64>()
            / den;
        let residual = |p: &(f64, f64, f64)| p.1 - my - slope * (p.0 - mx);
        let rms = (pts.iter().map(|p| p.2 * residual(p).powi(2)).sum::<f64>() / weight).sqrt();
        let coherence = pts.iter().map(|p| p.2 * residual(p).cos()).sum::<f64>() / weight;
        // Standard error of the slope: how far noise alone can move this delay.
        let error = rms * (weight / ((pts.len() - 2) as f64 * den)).sqrt();
        (slope.is_finite() && rms.is_finite() && coherence.is_finite() && error.is_finite())
            .then_some((-slope, rms, coherence, error))
    };
    let refine = line(
        &r,
        &c,
        ((n as f64) * 0.02).round() as usize,
        ((n as f64) * 0.4).round() as usize,
        8,
    )
    .filter(|&(d, r, _, _)| d.abs() <= 0.55 && r < 0.01)
    .map(|x| x.0);
    let mut bands = Vec::new();
    // A band that both sides fill and that still follows no one delay.
    let mut scattered = false;
    for (lo, hi) in [(200., 800.), (800., 3200.), (3200., 12800.)] {
        let first = (lo * n as f64 / f64::from(rate)).ceil() as usize;
        let last = (hi * n as f64 / f64::from(rate)).floor() as usize;
        match line(&rs, &cs, first, last, 3) {
            Some((delay, _, coherence, error)) if coherence >= 0.8 => {
                bands.push((chosen + delay, error));
            }
            Some(_) => scattered = true,
            None => {}
        }
    }
    // Bands too scattered to tell one delay from several: the range stays, and a
    // count of one says that one delay must not be claimed from it.
    let read = (bands.len() >= 2).then(|| band_range(&bands, super::bands_apart(rate)));
    let count = match read {
        _ if scattered => bands.len().min(1) as u8,
        Some((_, false)) => 1,
        _ => bands.len() as u8,
    };
    // All three bands give the lag within 0.05 sample of each other and of the
    // lag that is said, and so does the place where the two sounds overlap best.
    // Bands that only agree with each other prove another number than that one.
    let lag = refine.unwrap_or(fallback);
    let said = chosen + lag;
    let low = bands.iter().map(|b| b.0).fold(f64::INFINITY, f64::min);
    let high = bands.iter().map(|b| b.0).fold(f64::NEG_INFINITY, f64::max);
    let first = (200. * n as f64 / f64::from(rate)).ceil() as usize;
    let last = ((n as f64 * 0.4).floor() as usize).min(n / 2 - 1);
    let sizes = (first.max(1)..=last).filter_map(|k| {
        let (a, b) = (r[k].norm(), c[k].norm());
        (a > rp * 0.075 && b > cp * 0.075).then(|| 20. * (b / a).log10())
    });
    let (least, most) = sizes.fold((f64::INFINITY, f64::NEG_INFINITY), |(lo, hi), db| {
        (lo.min(db), hi.max(db))
    });
    let held = bands.len() == 3
        && most - least <= FLAT_DB
        && high - low <= FRACTION_APART
        && bands.iter().all(|b| (b.0 - said).abs() <= FRACTION_APART)
        && (overlap_fraction(reference, observed) - lag).abs() <= FRACTION_APART;
    PhaseFits {
        refine,
        range: read.map(|r| r.0),
        count,
        held,
    }
}

/// The fraction of a sample at which the correlation of the two, read between
/// its samples, is largest. A parabola through three of them leans to the
/// whole sample, so the cross spectrum is summed at the fraction itself.
fn overlap_fraction(reference: &[f32], observed: &[f32]) -> f64 {
    let size = (2 * reference.len()).next_power_of_two();
    let fft = FftPlanner::<f64>::new().plan_fft_forward(size);
    let transform = |v: &[f32]| {
        let mut z: Vec<_> = v.iter().map(|&x| Complex::new(f64::from(x), 0.)).collect();
        z.resize(size, Complex::new(0., 0.));
        fft.process(&mut z);
        z
    };
    let (r, c) = (transform(reference), transform(observed));
    let cross: Vec<_> = (1..size / 2).map(|k| c[k] * r[k].conj()).collect();
    let still = (c[0] * r[0].conj()).re;
    let step = std::f64::consts::TAU / size as f64;
    let score = |t: f64| {
        let turn = Complex::from_polar(1., step * t);
        let mut at = turn;
        let mut sum = 0.;
        for &x in &cross {
            sum += (x * at).re;
            at *= turn;
        }
        (still + 2. * sum).abs()
    };
    let (mut low, mut high) = (-0.75, 0.75);
    for _ in 0..24 {
        let third = (high - low) / 3.;
        if score(low + third) < score(high - third) {
            low += third;
        } else {
            high -= third;
        }
    }
    (low + high) / 2.
}

/// Bands whose readings cannot be told apart through their own scatter say one
/// delay, the better read ones weighing more; proven apart, the readings stand.
/// A reading that may be off by more than `apart` is left out only where two or
/// more others agree within `apart` and its own width holds all of them.
/// `false`: otherwise one delay cannot be claimed.
fn band_range(bands: &[(f64, f64)], apart: f64) -> ([f64; 2], bool) {
    const ERRORS: f64 = 3.0;
    let low = bands.iter().map(|b| b.0).fold(f64::INFINITY, f64::min);
    let high = bands.iter().map(|b| b.0).fold(f64::NEG_INFINITY, f64::max);
    let from = bands.iter().map(|b| b.0 - ERRORS * b.1);
    let to = bands.iter().map(|b| b.0 + ERRORS * b.1);
    if from.fold(f64::NEG_INFINITY, f64::max) > to.fold(f64::INFINITY, f64::min) {
        return ([low, high], true);
    }
    type Bands = Vec<(f64, f64)>;
    let (read, loose): (Bands, Bands) = bands.iter().partition(|b| b.1 <= apart);
    if !loose.is_empty() {
        let low = read.iter().map(|b| b.0).fold(f64::INFINITY, f64::min);
        let high = read.iter().map(|b| b.0).fold(f64::NEG_INFINITY, f64::max);
        let held = |b: &(f64, f64)| b.0 - b.1 <= low && high <= b.0 + b.1;
        if read.len() < 2 || high - low > apart || !loose.iter().all(held) {
            let low = bands.iter().map(|b| b.0).fold(f64::INFINITY, f64::min);
            let high = bands.iter().map(|b| b.0).fold(f64::NEG_INFINITY, f64::max);
            return ([low, high], false);
        }
    }
    let weights = read.iter().map(|b| b.1.max(1.0e-9).powi(-2));
    let total: f64 = weights.clone().sum();
    let one = read.iter().zip(weights).map(|(b, w)| b.0 * w).sum::<f64>() / total;
    ([one, one], true)
}

#[cfg(test)]
mod tests {
    use super::band_range;

    #[test]
    fn a_loose_band_is_left_out_only_where_its_width_holds_the_others() {
        let held = [(300.53, 1.89), (299.999, 0.003), (300.0, 0.00005)];
        let (range, claimed) = band_range(&held, 1.8375);
        assert!(claimed && range[1] - range[0] == 0.0 && (range[0] - 300.0).abs() < 0.001);
        // A band whose width stops short of the others keeps one delay unclaimed.
        let apart_from = [(300.53, 0.1), (299.999, 0.003), (300.0, 0.00005)];
        let (range, _) = band_range(&apart_from, 0.5);
        assert!(range[1] - range[0] > 0.5, "{range:?}");
        let loose_but_short = [(303.0, 1.89), (299.999, 0.003), (300.0, 0.00005)];
        let (range, claimed) = band_range(&loose_but_short, 1.8375);
        assert!(!claimed || range[1] - range[0] > 1.8375);
    }
}

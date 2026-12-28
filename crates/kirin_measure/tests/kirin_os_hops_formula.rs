//! The Reference comparison bins use Kirin OS's K weighting (no per-rate RLB gain and no
//! BS.1770-6 low-pass above 48 kHz). Remove together with `use_kirin_os_hop_formula` when
//! Kirin OS changes its formula.
use kirin_measure::reference_gain::visual::VisualMeter;
use std::f64::consts::PI;

/// Direct form II transposed biquad with a normalised a0.
#[derive(Clone, Copy)]
struct Biquad {
    b: [f64; 3],
    a: [f64; 2],
    z: [f64; 2],
}

impl Biquad {
    fn run(&mut self, x: f64) -> f64 {
        let y = self.b[0] * x + self.z[0];
        self.z[0] = self.b[1] * x - self.a[0] * y + self.z[1];
        self.z[1] = self.b[2] * x - self.a[1] * y;
        y
    }
}

/// Kirin OS's formula: the shelf and the RLB high-pass made at the file's own rate, nothing else.
fn weighting(rate: f64) -> [Biquad; 2] {
    let (f0, gain, q) = (1681.974450955533, 3.999843853973347, 0.7071752369554196);
    let k = (PI * f0 / rate).tan();
    let vh = 10f64.powf(gain / 20.0);
    let vb = vh.powf(0.4996667741545416);
    let a0 = 1.0 + k / q + k * k;
    let shelf = Biquad {
        b: [
            (vh + vb * k / q + k * k) / a0,
            2.0 * (k * k - vh) / a0,
            (vh - vb * k / q + k * k) / a0,
        ],
        a: [2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0],
        z: [0.0; 2],
    };
    let (f0, q) = (38.13547087602444, 0.5003270373238773);
    let k = (PI * f0 / rate).tan();
    let a0 = 1.0 + k / q + k * k;
    let high_pass = Biquad {
        b: [1.0, -2.0, 1.0],
        a: [2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0],
        z: [0.0; 2],
    };
    [shelf, high_pass]
}

/// `noise_peak` spreads noise up to Nyquist; 0 leaves only the two tones.
fn signal(rate: u32, noise_peak: f64) -> Vec<f32> {
    let mut seed = 0x2545_f491u32;
    (0..rate as usize * 3)
        .flat_map(|n| {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            let t = n as f64 / f64::from(rate);
            let noise = f64::from(seed) / f64::from(u32::MAX) - 0.5;
            let low = 0.2 * (2.0 * PI * 60.0 * t).sin();
            let high = 0.1 * (2.0 * PI * 5000.0 * t).sin();
            let left = (low + high + noise_peak * noise) as f32;
            [left, left * 0.7]
        })
        .collect()
}

#[test]
fn comparison_bins_match_the_kirin_os_formula_from_the_first_window() {
    for rate in [44_100u32, 48_000, 96_000, 192_000] {
        let pcm = signal(rate, 0.05);
        let tick = rate as usize / 10;
        let mut meter = VisualMeter::new(rate, 2).unwrap();
        let mut filters = [weighting(f64::from(rate)), weighting(f64::from(rate))];
        let mut energies = Vec::new();
        let mut windows = 0;
        for block in pcm.chunks_exact(tick * 2) {
            let mut energy = 0.0;
            for frame in block.as_chunks::<2>().0 {
                for (channel, stages) in filters.iter_mut().enumerate() {
                    let shelved = stages[0].run(f64::from(frame[channel]));
                    let y = stages[1].run(shelved);
                    energy += y * y;
                }
            }
            energies.push(energy);
            assert!(block.chunks(1024).all(|part| meter.push(part)));
            let ours = meter.finish_bin().unwrap().momentary_lufs;
            if energies.len() < 4 {
                continue;
            }
            let sum: f64 = energies[energies.len() - 4..].iter().sum();
            let expected = -0.691 + 10.0 * (sum / (4 * tick) as f64).log10();
            assert!(
                (ours - expected).abs() <= 0.01,
                "{rate} Hz window {windows}: {ours} vs {expected}"
            );
            windows += 1;
        }
        assert!(windows >= 20);
    }
}

#[test]
fn the_capture_meter_keeps_the_rate_normalised_gain() {
    let rate = 192_000u32;
    // Tones only: the capture meter also drops what lies above 24 kHz (BS.1770-6), so noise
    // there would hide the gain difference this test is about.
    let pcm = signal(rate, 0.0);
    let read = |mut meter: VisualMeter| {
        let mut last = f64::NAN;
        for block in pcm.chunks_exact(rate as usize / 10 * 2) {
            assert!(block.chunks(1024).all(|part| meter.push(part)));
            last = meter.finish_bin().unwrap().momentary_lufs;
        }
        last
    };
    let compared = read(VisualMeter::new(rate, 2).unwrap());
    let shown = read(VisualMeter::capture(rate, 2).unwrap());
    let gain = shown - compared;
    assert!(
        (0.02..0.05).contains(&gain),
        "normalised gain at 192 kHz: {gain}"
    );
}

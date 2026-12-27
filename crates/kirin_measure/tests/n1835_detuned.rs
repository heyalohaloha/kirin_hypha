use kirin_measure::measure_noise_stationarity::{mains_and_noise_stationarity, Stationarity};
struct Noise(u64);
impl Noise {
    fn random(&mut self) -> f64 {
        let mut x = self.0;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.0 = x;
        (x >> 11) as f64 * (1. / (1_u64 << 53) as f64)
    }
    fn gaussian(&mut self) -> f64 {
        let a = self.random();
        let b = self.random();
        (-2. * (-a).ln_1p()).sqrt() * (std::f64::consts::TAU * b).cos()
    }
}
#[test]
#[ignore = "600 deterministic detuned stationary combinations; run on supervisor machine"]
fn n1835_detuned_receipt() {
    use std::io::Write;
    let mut out = std::fs::File::create(std::env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\tcase\tfrequency\tharmonics\ttake\texpected\tactual\tstatus"
    )
    .unwrap();
    let mut wrong = 0;
    let mut missing = 0;
    let mut rows = 0;
    let frequencies = [49.8, 49.9, 50.1, 50.2, 59.8, 59.9, 60.1, 60.2];
    for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
        let n = rate as usize / 10;
        for i in 0..100 {
            let f = frequencies[i % 8];
            let count = i % 20 + 1;
            let mut rng = Noise(2342 + u64::from(rate) * 100 + i as u64);
            let phase: Vec<_> = (0..count)
                .map(|_| std::f64::consts::TAU * rng.random() - std::f64::consts::PI)
                .collect();
            let mut x: Vec<_> = (0..4 * n)
                .map(|j| {
                    let t = j as f64 / f64::from(rate);
                    phase
                        .iter()
                        .enumerate()
                        .map(|(k, p)| {
                            (std::f64::consts::TAU * f * (k + 1) as f64 * t + p).sin()
                                / (k + 1) as f64
                        })
                        .sum::<f64>()
                })
                .collect();
            let rms = (x.iter().map(|v| v * v).sum::<f64>() / x.len() as f64).sqrt();
            for y in &mut x {
                *y = (*y / rms + if i % 2 == 1 { 0.3 * rng.gaussian() } else { 0. }) * 1e-7;
            }
            let windows = std::array::from_fn(|k| &x[k * n..(k + 1) * n]);
            let got = mains_and_noise_stationarity(windows, rate);
            wrong += usize::from(got == Stationarity::Moved);
            missing += usize::from(got == Stationarity::Insufficient);
            rows += 1;
            writeln!(
                out,
                "{rate}\t{}\t{f}\t{count}\t{i}\tstationary\t{got:?}\t{}",
                if i % 2 == 0 { "hum_only" } else { "mixed" },
                if got == Stationarity::Moved || got == Stationarity::Insufficient {
                    "FAIL"
                } else {
                    "PASS"
                }
            )
            .unwrap();
        }
    }
    println!("detuned stationary rows={rows} false_moved={wrong} unresolved={missing}");
    assert_eq!(rows, 600);
    assert!(wrong <= 6);
    assert_eq!(missing, 0);
}

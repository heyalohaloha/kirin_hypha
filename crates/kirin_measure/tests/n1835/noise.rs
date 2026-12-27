//! Explicit cross-language xorshift64 and Box--Muller diagnostic generator.
pub(super) struct Noise(u64);
impl Noise {
    pub(super) fn new(seed: u64) -> Self {
        assert!(seed != 0);
        Self(seed)
    }
    pub(super) fn uniform(&mut self) -> f64 {
        let mut x = self.0;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.0 = x;
        (x >> 11) as f64 * (1. / (1_u64 << 53) as f64)
    }
    pub(super) fn gaussian(&mut self) -> f64 {
        let a = self.uniform();
        let b = self.uniform();
        (-2. * (-a).ln_1p()).sqrt() * (std::f64::consts::TAU * b).cos()
    }
}
#[test]
#[ignore = "independent Python common_noise.py f32 source directory"]
fn n1835_cross_language_noise() {
    let dir = std::path::PathBuf::from(std::env::var_os("KIRIN_N1835_NOISE_DIR").unwrap());
    let mut count = 0;
    for rate in [44100_u64, 48000, 88200, 96000, 176400, 192000] {
        for lev in [-100_i32, -80, -70] {
            for take in 1..=3 {
                let seed = 2342000 + rate * 7 + take * 17 + u64::from(lev.unsigned_abs());
                let mut random = Noise::new(seed);
                let rms = 10_f64.powf(f64::from(lev) / 20.);
                let raw = std::fs::read(dir.join(format!("{rate}-{lev}-{take}.f32"))).unwrap();
                assert_eq!(raw.len(), 4096 * 4);
                for (i, b) in raw.as_chunks::<4>().0.iter().enumerate() {
                    let actual = (random.gaussian() * rms) as f32;
                    let expected = f32::from_le_bytes(*b);
                    assert_eq!(
                        actual.to_bits(),
                        expected.to_bits(),
                        "rate={rate} lev={lev} take={take} sample={i}"
                    );
                    count += 1;
                }
            }
        }
    }
    assert_eq!(count, 6 * 3 * 3 * 4096);
}

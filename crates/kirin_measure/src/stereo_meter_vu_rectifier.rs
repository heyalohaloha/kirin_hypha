// Fixed 8-point cardinal Kaiser fractional phases; identical C++ coefficients.
const PHASE: [[f64; 8]; 3] = [
    [
        -1.782188427937e-02,
        5.579649207239e-02,
        -1.521572481909e-01,
        8.976560710076e-01,
        2.833732180275e-01,
        -9.146045776826e-02,
        3.285685836868e-02,
        -8.243049237675e-03,
    ],
    [
        -1.763897714949e-02,
        6.104648738724e-02,
        -1.660083331299e-01,
        6.226008228922e-01,
        6.226008228922e-01,
        -1.660083331299e-01,
        6.104648738724e-02,
        -1.763897714949e-02,
    ],
    [
        -8.243049237675e-03,
        3.285685836868e-02,
        -9.146045776826e-02,
        2.833732180275e-01,
        8.976560710076e-01,
        -1.521572481909e-01,
        5.579649207239e-02,
        -1.782188427937e-02,
    ],
];
#[derive(Clone, Copy)]
pub(super) struct Rectifier {
    history: [f64; 8],
    at: usize,
    factor: usize,
}
impl Rectifier {
    pub(super) fn new(rate: u32) -> Self {
        Self {
            history: [0.; 8],
            at: 0,
            factor: if rate <= 48000 {
                4
            } else if rate <= 96000 {
                2
            } else {
                1
            },
        }
    }
    pub(super) fn reset(&mut self) {
        self.history.fill(0.);
        self.at = 0;
    }
    pub(super) fn push(&mut self, sample: f64) -> f64 {
        if self.factor == 1 {
            return sample.abs();
        }
        self.history[self.at] = sample;
        self.at = (self.at + 1) & 7;
        let mut v = self.history[(self.at + 3) & 7].abs();
        for (i, p) in PHASE.iter().enumerate() {
            if self.factor == 2 && i != 1 {
                continue;
            }
            v += p
                .iter()
                .enumerate()
                .map(|(j, c)| self.history[(self.at + j) & 7] * c)
                .sum::<f64>()
                .abs();
        }
        v / self.factor as f64
    }
}

//! Display retention only. No Record, integrated or LRA computation uses this.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum MetricMode {
    Absolute,
    Delta,
}
#[derive(Clone, Copy, Debug)]
pub(crate) enum MeanKind {
    Energy,
    Maximum,
    Arithmetic,
}
impl MetricMode {
    pub(crate) fn kinds(self) -> [MeanKind; 5] {
        // Full paths: the unwind gate does not accept a glob import in a shipping source.
        match self {
            Self::Absolute => [
                MeanKind::Energy,
                MeanKind::Energy,
                MeanKind::Maximum,
                MeanKind::Arithmetic,
                MeanKind::Arithmetic,
            ],
            Self::Delta => [MeanKind::Arithmetic; 5],
        }
    }
}
#[derive(Clone, Copy, Debug, Default)]
pub(crate) struct Mean {
    scale: f64,
    sum: f64,
    weight: u64,
}
impl Mean {
    pub(crate) fn push(&mut self, x: f64, weight: u16, kind: MeanKind) {
        if !x.is_finite() || weight == 0 {
            return;
        }
        let w = f64::from(weight);
        match kind {
            MeanKind::Energy => {
                if self.weight == 0 {
                    self.scale = x;
                    self.sum = w;
                } else if x > self.scale {
                    self.sum = self.sum * 10_f64.powf((self.scale - x) / 10.) + w;
                    self.scale = x;
                } else {
                    self.sum += w * 10_f64.powf((x - self.scale) / 10.);
                }
            }
            MeanKind::Maximum => {
                self.scale = if self.weight == 0 {
                    x
                } else {
                    self.scale.max(x)
                };
            }
            MeanKind::Arithmetic => {
                self.sum += x * w;
            }
        }
        self.weight += u64::from(weight);
    }
    pub(crate) fn finish(self, kind: MeanKind) -> Option<f64> {
        if self.weight == 0 {
            return None;
        }
        let v = match kind {
            MeanKind::Energy => self.scale + 10. * (self.sum / self.weight as f64).log10(),
            MeanKind::Maximum => self.scale,
            MeanKind::Arithmetic => self.sum / self.weight as f64,
        };
        v.is_finite().then_some(v)
    }
}

//! Paths with a known response: each is built from digital operations, so the
//! truth at any frequency is the same formula evaluated on the unit circle.
use kirin_measure::{
    measure_export::{Plan, SignalKind, Source, Wrapper},
    measure_probe_response::{
        log_sweep::{inverse_floor, Separated},
        QualifiedSweepObservation as Take, QuietFloor, SweepNoiseFloor,
    },
    measure_probe_signal::{Probe, ProbePlan},
    measure_result_owner::{MeasureResultOwner, MeasureRunContext, MeasureTicket},
};
use rustfft::num_complex::Complex;
use std::{f64::consts::TAU, num::NonZeroU64};

pub type C = Complex<f64>;
pub const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];

#[derive(Clone)]
pub enum Stage {
    /// b0 b1 b2 / 1 a1 a2
    Biquad([f64; 5]),
    Fir(Vec<f64>),
}

impl Stage {
    fn run(&self, x: &[f64]) -> Vec<f64> {
        match self {
            Stage::Biquad([b0, b1, b2, a1, a2]) => {
                let (mut x1, mut x2, mut y1, mut y2) = (0., 0., 0., 0.);
                x.iter()
                    .map(|&v| {
                        let y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                        (x2, x1, y2, y1) = (x1, v, y1, y);
                        y
                    })
                    .collect()
            }
            Stage::Fir(h) => {
                let taps: Vec<(usize, f64)> = h
                    .iter()
                    .copied()
                    .enumerate()
                    .filter(|t| t.1 != 0.)
                    .collect();
                (0..x.len())
                    .map(|n| {
                        taps.iter()
                            .take_while(|t| t.0 <= n)
                            .map(|&(k, v)| v * x[n - k])
                            .sum()
                    })
                    .collect()
            }
        }
    }
    fn at(&self, w: f64) -> C {
        let z = |k: f64| C::from_polar(1., -w * k);
        match self {
            Stage::Biquad([b0, b1, b2, a1, a2]) => {
                (z(0.) * *b0 + z(1.) * *b1 + z(2.) * *b2) / (z(0.) + z(1.) * *a1 + z(2.) * *a2)
            }
            Stage::Fir(h) => h
                .iter()
                .enumerate()
                .filter(|t| *t.1 != 0.)
                .map(|(k, v)| z(k as f64) * *v)
                .sum(),
        }
    }
}

fn peak(fs: f64, f0: f64, q: f64, db: f64) -> Stage {
    let (a, w) = (10f64.powf(db / 40.), TAU * f0 / fs);
    let al = w.sin() / (2. * q);
    let a0 = 1. + al / a;
    Stage::Biquad(
        [
            1. + al * a,
            -2. * w.cos(),
            1. - al * a,
            -2. * w.cos(),
            1. - al / a,
        ]
        .map(|v| v / a0),
    )
}

fn shelf(fs: f64, f0: f64, db: f64, high: bool) -> Stage {
    let (a, w) = (10f64.powf(db / 40.), TAU * f0 / fs);
    let (c, k) = (w.cos(), 2. * a.sqrt() * w.sin() / std::f64::consts::SQRT_2);
    let s = if high { -1. } else { 1. };
    let a0 = (a + 1.) + s * (a - 1.) * c + k;
    Stage::Biquad(
        [
            a * ((a + 1.) - s * (a - 1.) * c + k),
            s * 2. * a * ((a - 1.) - s * (a + 1.) * c),
            a * ((a + 1.) - s * (a - 1.) * c - k),
            -s * 2. * ((a - 1.) + s * (a + 1.) * c),
            (a + 1.) + s * (a - 1.) * c - k,
        ]
        .map(|v| v / a0),
    )
}

fn allpass(fs: f64, f0: f64, q: f64) -> Stage {
    let w = TAU * f0 / fs;
    let al = w.sin() / (2. * q);
    let a0 = 1. + al;
    Stage::Biquad([1. - al, -2. * w.cos(), 1. + al, -2. * w.cos(), 1. - al].map(|v| v / a0))
}

fn paths(g: f64, d: usize) -> Stage {
    let mut h = vec![0.; d + 1];
    h[0] = 1.;
    h[d] += g;
    Stage::Fir(h)
}

fn delay(d: usize) -> Stage {
    let mut h = vec![0.; d + 1];
    h[d] = 1.;
    Stage::Fir(h)
}

/// Symmetric taps: a flat path and one windowed band added around the middle.
fn linear_phase(fs: f64, f0: f64, gain: f64) -> Stage {
    const HALF: usize = 127;
    let h: Vec<f64> = (0..=2 * HALF)
        .map(|n| {
            let m = n as f64 - HALF as f64;
            let w = 0.5 + 0.5 * (std::f64::consts::PI * m / (HALF + 1) as f64).cos();
            let band = gain * w * (TAU * f0 / fs * m).cos() / HALF as f64 * 2.;
            band + if n == HALF { 1. } else { 0. }
        })
        .collect();
    Stage::Fir(h)
}

pub fn systems(fs: f64) -> Vec<(&'static str, Vec<Stage>)> {
    let one = peak(fs, 1000., 1., 6.);
    let three = vec![
        shelf(fs, 200., -4., false),
        peak(fs, 2500., 2., 5.),
        shelf(fs, 8000., -6., true),
    ];
    let five = [
        three.clone(),
        vec![peak(fs, 14_000., 1.5, 4.), peak(fs, 60., 1., -3.)],
    ]
    .concat();
    vec![
        ("delay0", vec![delay(0)]),
        ("delay1", vec![delay(1)]),
        ("delay7", vec![delay(7)]),
        ("delay64", vec![delay(64)]),
        ("delay480", vec![delay(480)]),
        ("eq1", vec![one]),
        ("eq3", three),
        ("eq5", five),
        ("paths_half_5", vec![paths(0.5, 5)]),
        ("paths_07_1", vec![paths(0.7, 1)]),
        ("allpass", vec![allpass(fs, 1000., 0.7)]),
        ("linear_1k", vec![linear_phase(fs, 1000., 0.6)]),
        ("linear_12k", vec![linear_phase(fs, 12_000., -0.4)]),
    ]
}

pub fn truth(stages: &[Stage], fs: f64, hz: f64) -> C {
    stages
        .iter()
        .fold(C::new(1., 0.), |h, s| h * s.at(TAU * hz / fs))
}

pub fn ticket(rate: u32) -> MeasureTicket {
    MeasureResultOwner::new()
        .unwrap()
        .begin(MeasureRunContext {
            project_hash: "c1points".into(),
            pre_instance_id: "pre".into(),
            post_instance_id: "post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: rate,
            buffer_frames: 512,
            source: Source::Signal,
            plan: Plan {
                id: "sweep".into(),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![-18.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: u64::from(rate) / 5,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        })
        .unwrap()
}

pub fn zero() -> SweepNoiseFloor {
    SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap()
}

pub fn sweep(rate: u32) -> Vec<f32> {
    ProbePlan {
        rate_hz: rate,
        seed: 17,
        sync_peak_dbfs: None,
        probe: Probe::Sweep { peak_dbfs: -18. },
    }
    .build_offline()
    .unwrap()
    .samples()
    .to_vec()
}

pub fn response(stages: &[Stage], pre: &[f32]) -> Vec<f32> {
    let mut x: Vec<f64> = pre.iter().map(|&v| f64::from(v)).collect();
    for s in stages {
        x = s.run(&x);
    }
    x.into_iter().map(|v| v as f32).collect()
}

/// Three takes of the same path, read the way the product reads them.
pub fn takes(rate: u32, pre: &[f32], post: &[f32]) -> Option<(MeasureTicket, [Take; 3])> {
    let ticket = ticket(rate);
    let tolerance = inverse_floor(pre, rate, zero())?;
    let mut takes = [1, 2, 3].map(|id| {
        let id = NonZeroU64::new(id).unwrap();
        Take::from_aligned_capture(ticket, id, pre, post, rate, 0.0, zero()).unwrap()
    });
    for take in &mut takes {
        let part = Separated::from_measured(take, rate, tolerance)?;
        part.linear_response(take)?;
    }
    Some((ticket, takes))
}

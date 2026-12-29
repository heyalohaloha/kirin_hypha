//! The marks of a stopped measurement and the equalisers they are sent through.
use kirin_measure::measure_probe_signal::{Probe, ProbePlan, ProbeTable};
use std::f64::consts::{SQRT_2, TAU};

pub const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];

#[derive(Clone, Copy, Debug)]
pub enum Band {
    High(f64, f64),
    Low(f64, f64),
    Peak(f64, f64),
}

/// RBJ cookbook sections: shelves of slope 1, peaks of Q 1.
pub fn filter(section: Band, rate: u32, x: &mut [f32]) {
    let (f0, db) = match section {
        Band::High(f, g) | Band::Low(f, g) | Band::Peak(f, g) => (f, g),
    };
    let a = 10f64.powf(db / 40.);
    let (s, c) = (TAU * f0 / f64::from(rate)).sin_cos();
    let (b, d) = match section {
        Band::Peak(..) => {
            let al = s / 2.;
            (
                [1. + al * a, -2. * c, 1. - al * a],
                [1. + al / a, -2. * c, 1. - al / a],
            )
        }
        Band::High(..) | Band::Low(..) => {
            // The low shelf is the high shelf with the cosine turned over.
            let side = if matches!(section, Band::High(..)) {
                1.
            } else {
                -1.
            };
            let k = side * c;
            let r = 2. * a.sqrt() * s / 2. * SQRT_2;
            (
                [
                    a * ((a + 1.) + (a - 1.) * k + r),
                    side * -2. * a * ((a - 1.) + (a + 1.) * k),
                    a * ((a + 1.) + (a - 1.) * k - r),
                ],
                [
                    (a + 1.) - (a - 1.) * k + r,
                    side * 2. * ((a - 1.) - (a + 1.) * k),
                    (a + 1.) - (a - 1.) * k - r,
                ],
            )
        }
    };
    let (mut x1, mut x2, mut y1, mut y2) = (0., 0., 0., 0.);
    for v in x {
        let input = f64::from(*v);
        let y = (b[0] * input + b[1] * x1 + b[2] * x2 - d[1] * y1 - d[2] * y2) / d[0];
        (x2, x1, y2, y1) = (x1, input, y1, y);
        *v = y as f32;
    }
}

fn mark(rate: u32) -> Vec<f32> {
    ProbeTable::safety_mark_offline(rate, -6000)
        .unwrap()
        .samples()
        .to_vec()
}

/// What the product correlates, as (pilot, reference start, length): the first
/// mark of a stopped pair, the whole sync prefix of a recipe or signal take, and
/// its middle half, used once the first mark is confirmed.
pub fn apertures(rate: u32) -> [(Vec<f32>, usize, usize); 3] {
    let mark = mark(rate);
    let first = (mark.len() / 2).min(4096);
    let from = (mark.len() - first) / 2;
    let plan = ProbePlan {
        rate_hz: rate,
        seed: 0,
        sync_peak_dbfs: Some(-60.),
        probe: Probe::Sine {
            hz: 1_000.,
            frames: rate / 10,
            peak_dbfs: -18.,
        },
    };
    let table = plan.build_offline().unwrap();
    let sync = table.samples()[..table.sync_frames()].to_vec();
    assert_eq!(sync.len(), 4096);
    [
        (mark, from, first),
        (sync.clone(), 0, 4096),
        (sync, 1024, 2048),
    ]
}

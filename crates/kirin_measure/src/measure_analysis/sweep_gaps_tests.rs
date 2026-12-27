//! A bin the path removes must not take the other frequencies with it. The
//! paths are made here by editing the sweep's own spectrum, so what every
//! frequency must read is known without the analysis under test.
use super::floor_tests::{measured, sweep_at, ticket_at};
use super::*;
use crate::measure_probe_response::RepeatedGain;
use std::num::NonZeroU64;

const RATE: u32 = 48_000;

/// The sweep with every bin in `removed` (Hz) taken out.
fn without(pre: &[f32], removed: std::ops::Range<f64>) -> Vec<f32> {
    let n = pre.len();
    let mut x: Vec<_> = pre
        .iter()
        .map(|&v| Complex::new(f64::from(v), 0.))
        .collect();
    let mut planner = FftPlanner::<f64>::new();
    planner.plan_fft_forward(n).process(&mut x);
    for (i, v) in x.iter_mut().enumerate() {
        let hz = i.min(n - i) as f64 * f64::from(RATE) / n as f64;
        if removed.contains(&hz) {
            *v = Complex::default();
        }
    }
    planner.plan_fft_inverse(n).process(&mut x);
    x.iter().map(|v| (v.re / n as f64) as f32).collect()
}

struct Read {
    bins: Vec<ResponseBin>,
    rows: Vec<[Option<Level>; 4]>,
}

fn read(pre: &[f32], post: &[f32]) -> Read {
    let floor = measured(1e-7);
    let tolerance = inverse_floor(pre, RATE, floor).unwrap();
    let ticket = ticket_at(RATE);
    let id = NonZeroU64::new(1).unwrap();
    let mut take = Take::from_aligned_capture(ticket, id, pre, post, RATE, 0.0, floor).unwrap();
    let parts = Separated::from_measured(&take, RATE, tolerance)
        .expect("one missing bin took the whole measurement");
    let rows = parts.sections().unwrap();
    parts.linear_response(&mut take).unwrap();
    Read {
        bins: take.bins().to_vec(),
        rows,
    }
}

fn gain_at(read: &Read, hz: f64) -> Option<f64> {
    let i = (hz * f64::from(RESPONSE_FRAMES) / f64::from(RATE)).round() as usize;
    read.bins[i].gain_db
}

fn bin_hz(i: usize) -> f64 {
    i as f64 * f64::from(RATE) / f64::from(RESPONSE_FRAMES)
}

/// Every reading that is given must be flat; no order may be reported.
fn flat_where_read(got: &Read, range: std::ops::Range<f64>) -> usize {
    let mut read = 0;
    for b in got.bins.iter().filter(|b| range.contains(&b.hz)) {
        if let Some(db) = b.gain_db {
            assert!(db.abs() <= 0.05, "{} Hz: {db}", b.hz);
            read += 1;
        }
    }
    read
}

fn no_order(got: &Read) {
    for (row, hz) in got.rows.iter().zip(FREQ) {
        for level in row {
            assert!(
                !matches!(level, Some(Level::ObservedDb(_))),
                "{hz}: {level:?}"
            );
        }
    }
}

#[test]
fn one_missing_bin_leaves_the_other_frequencies() {
    let pre = sweep_at(RATE);
    let hole = bin_hz(4096);
    let got = read(&pre, &without(&pre, hole - 0.1..hole + 0.1));
    assert_eq!(gain_at(&got, hole), None);
    let count = flat_where_read(&got, 20.0..20_000.);
    assert!(count > 50_000, "{count}");
    assert!(gain_at(&got, 1000.).is_some());
    no_order(&got);
    let at_1k = FREQ.iter().position(|f| *f == 1000.).unwrap();
    assert_eq!(got.rows[at_1k][0], Some(Level::BelowFloor));
}

#[test]
fn a_removed_band_leaves_the_band_that_passed() {
    let pre = sweep_at(RATE);
    let got = read(&pre, &without(&pre, 5000.0..30_000.));
    assert_eq!(gain_at(&got, 10_000.), None);
    let db = gain_at(&got, 1000.).expect("1 kHz");
    assert!(db.abs() <= 0.05, "{db}");
    no_order(&got);
}

#[test]
fn a_harmonic_is_still_found_beside_a_missing_bin() {
    let pre = sweep_at(RATE);
    let amplitude = pre.iter().fold(0.0_f64, |a, x| a.max(f64::from(x.abs())));
    // Third order, -60 dB: cos(3t) = 4 cos^3 t - 3 cos t.
    let h = 1e-3;
    let distorted: Vec<f32> = pre
        .iter()
        .map(|&v| {
            let c = f64::from(v) / amplitude;
            (f64::from(v) + h * amplitude * (4. * c * c * c - 3. * c)) as f32
        })
        .collect();
    let whole = read(&pre, &distorted);
    let hole = bin_hz(28_000);
    let got = read(&pre, &without(&distorted, hole - 0.1..hole + 0.1));
    let at_1k = FREQ.iter().position(|f| *f == 1000.).unwrap();
    let (Some(Level::ObservedDb(a)), Some(Level::ObservedDb(b))) =
        (whole.rows[at_1k][1], got.rows[at_1k][1])
    else {
        panic!("{:?} {:?}", whole.rows[at_1k][1], got.rows[at_1k][1]);
    };
    assert!((a - b).abs() < 0.1 && (b + 60.).abs() < 0.5, "{a} {b}");
}

/// The neighbours' size and the joined points stand in for a missing bin only
/// inside window and witness calculations. What is shown, saved or listed at a
/// missing frequency stays without a value.
#[test]
fn a_missing_frequency_is_never_given_a_borrowed_value() {
    let pre = sweep_at(RATE);
    let df = bin_hz(1);
    let at_1k = (1000. / df).round() as usize;
    let dense_i = (0..dense::DENSE_COUNT)
        .min_by(|&a, &b| {
            let off = |i: usize| (dense::center(i) - 1000.).abs();
            off(a).total_cmp(&off(b))
        })
        .unwrap();
    let near = (dense::center(dense_i) / df).round() as usize;
    // One, two and several bins: the first two are what the witness joins.
    for (first, count) in [(at_1k, 1), (at_1k, 2), (near, 1), (at_1k, near - at_1k + 1)] {
        let post = without(&pre, bin_hz(first) - 0.1..bin_hz(first + count - 1) + 0.1);
        let floor = measured(1e-7);
        let tolerance = inverse_floor(&pre, RATE, floor).unwrap();
        let ticket = ticket_at(RATE);
        let takes = [1, 2, 3].map(|id| {
            let id = NonZeroU64::new(id).unwrap();
            let mut take =
                Take::from_aligned_capture(ticket, id, &pre, &post, RATE, 0.0, floor).unwrap();
            let parts = Separated::from_measured(&take, RATE, tolerance).unwrap();
            parts.linear_response(&mut take).unwrap();
            take
        });
        let gains = crate::measure_probe_response::summarize_qualified_sweep_repeats(
            ticket,
            takes.each_ref(),
        )
        .unwrap();
        for (k, gain) in gains.iter().enumerate().skip(first).take(count) {
            let b = takes[0].bins()[k];
            assert_eq!((b.gain_db, b.phase_radians), (None, None), "{k}");
            assert_eq!(b.group_delay_seconds, None, "{k}");
            assert!(
                !matches!(gain, RepeatedGain::Measured { .. }),
                "{k}: {gain:?}"
            );
        }
        let points = dense::from_qualified(ticket, &takes, &gains, RATE).unwrap();
        for (i, p) in points.iter().enumerate() {
            let k = (dense::center(i) / df).round() as usize;
            if (first..first + count).contains(&k) {
                assert_eq!(
                    (p.gain_db, p.phase_aligned, p.delay_seconds, p.count),
                    (None, None, None, 0),
                    "{i}"
                );
            }
        }
    }
}

/// Numbers audit 1, counter-example 17: one deep notch bin, 0 dB elsewhere.
#[test]
fn numbers1_counter_17_one_notch_bin_takes_nothing_else() {
    let pre = sweep_at(RATE);
    let hole = bin_hz(4096);
    let got = read(&pre, &without(&pre, hole - 0.1..hole + 0.1));
    let at_1k = gain_at(&got, 1000.);
    let count = flat_where_read(&got, 20.0..20_000.);
    println!(
        "NUM1\t17\t{RATE}\tgain_1k_dB\t{at_1k:?}\ttruth 0\tnotch {:?}\tbins_read {count}",
        gain_at(&got, hole)
    );
    assert!(at_1k.unwrap().abs() < 0.001);
}

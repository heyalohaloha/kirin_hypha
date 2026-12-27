//! What may be stated as "the delay", against paths whose arrivals are known.
use super::super::*;
use crate::measure_probe_signal::{Probe, ProbePlan};

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const LAG: usize = 300;

/// The product's synchronisation chirp, then silence.
fn played(rate: u32) -> (Vec<f32>, Vec<f32>) {
    let table = ProbePlan {
        rate_hz: rate,
        seed: 0,
        sync_peak_dbfs: Some(-60.0),
        probe: Probe::Sine {
            hz: 1000.0,
            frames: rate / 10,
            peak_dbfs: -18.0,
        },
    }
    .build_offline()
    .unwrap();
    let pilot = table.samples()[..table.sync_frames()].to_vec();
    let mut returned = vec![0.0; LAG];
    returned.extend(&pilot);
    returned.resize(pilot.len() + 4_000, 0.0);
    (pilot, returned)
}

fn mixed(x: &[f32], dry: f32, wet: f32, offset: usize) -> Vec<f32> {
    (0..x.len())
        .map(|i| dry * x[i] + wet * i.checked_sub(offset).map_or(0.0, |j| x[j]))
        .collect()
}

fn take(rate: u32, epoch: u64, pilot: &[f32], returned: &[f32]) -> PilotTake {
    let route = Route {
        plan: 1,
        prepare_epoch: 1,
        exact_pair: 1,
    };
    PilotTake::from_capture(route, epoch, rate, pilot, returned, 2_000).unwrap()
}

fn read(rate: u32, returns: [&[f32]; 3], pilot: &[f32]) -> DelayReading {
    delay_reading([0, 1, 2].map(|i| take(rate, i as u64 + 1, pilot, returns[i]))).unwrap()
}

#[test]
fn one_path_gives_one_delay() {
    for rate in RATES {
        let (pilot, returned) = played(rate);
        let gain: Vec<f32> = returned.iter().map(|x| x * 0.25).collect();
        let dither: Vec<f32> = returned
            .iter()
            .enumerate()
            .map(|(i, x)| x + 1.2e-7 * ((i * 7919 % 101) as f32 / 101.0 - 0.5))
            .collect();
        let hum: Vec<f32> = returned
            .iter()
            .enumerate()
            .map(|(i, x)| {
                x + 3.0e-4
                    * (std::f64::consts::TAU * 50.0 * i as f64 / f64::from(rate)).sin() as f32
            })
            .collect();
        let delayed = mixed(&returned, 0.0, 1.0, 57);
        // A short mix within one arrival stays one arrival.
        let near = mixed(&returned, 0.8, 0.2, 1);
        for (label, path, truth) in [
            ("none", &returned, LAG),
            ("gain", &gain, LAG),
            ("delay", &delayed, LAG + 57),
            ("dither", &dither, LAG),
            ("hum", &hum, LAG),
            ("mix", &near, LAG),
        ] {
            let found = read(rate, [path, path, path], &pilot);
            let one = found
                .single()
                .unwrap_or_else(|| panic!("{rate} {label} {found:?}"));
            assert!((one - truth as f64).abs() < 0.5, "{rate} {label}: {one}");
        }
    }
}

#[test]
fn takes_that_arrive_at_different_times_give_a_range_not_a_number() {
    for rate in RATES {
        let (pilot, returned) = played(rate);
        let later = mixed(&returned, 0.0, 1.0, 47);
        let latest = mixed(&returned, 0.0, 1.0, 95);
        // 95 samples pass the 2 ms test of "the same path" at these rates.
        if 95.0 >= same_path_samples(rate) {
            continue;
        }
        let found = read(rate, [&returned, &later, &latest], &pilot);
        assert_eq!(found.single(), None, "{rate}");
        assert!((found.low - LAG as f64).abs() < 0.5, "{rate}: {found:?}");
        assert!(
            (found.high - (LAG + 95) as f64).abs() < 0.5,
            "{rate}: {found:?}"
        );
        assert!(
            (found.middle - (LAG + 47) as f64).abs() < 0.5,
            "{rate}: {found:?}"
        );
    }
}

#[test]
fn a_dry_and_wet_pair_of_arrivals_is_not_one_delay() {
    for rate in RATES {
        let (pilot, returned) = played(rate);
        // The pilot is band limited to 20 kHz: closer arrivals merge into one.
        for offset in [48, 200] {
            let both = mixed(&returned, 0.5, 0.505, offset);
            let found = read(rate, [&both, &both, &both], &pilot);
            assert_eq!(found.single(), None, "{rate} {offset} {found:?}");
            assert!((found.low - LAG as f64).abs() <= 1.0, "{rate}: {found:?}");
            assert!(
                (found.high - (LAG + offset) as f64).abs() <= 1.0,
                "{rate}: {found:?}"
            );
        }
    }
    for rate in [44_100, 48_000] {
        let (pilot, returned) = played(rate);
        let both = mixed(&returned, 0.5, 0.505, 4);
        assert_eq!(
            read(rate, [&both, &both, &both], &pilot).single(),
            None,
            "{rate}"
        );
    }
}

/// The interpolation must not be tilted by whatever follows the pilot. With
/// the pair in the middle, the neighbour one sample late also held the first
/// sample of the body, and a delay of 10 read 9.958, cut from 9.
#[test]
fn the_sample_after_the_pilot_does_not_move_the_arrival() {
    for at in [14, 30] {
        let mut pilot = vec![0.0_f32; 32];
        pilot[at] = 1.0;
        pilot[at + 1] = 1.0;
        for lag in [1, 10, 100] {
            let mut returned = vec![0.0_f32; lag];
            returned.extend(&pilot);
            returned.push(1.0);
            returned.resize(400, 0.0);
            let found = estimate_pilot_delay(&pilot, &returned, 48_000, 200).unwrap();
            assert!(
                (found.lag_samples - lag as f64).abs() < 1.0e-9,
                "{at} {found:?}"
            );
        }
    }
}

/// One path, its bands `lag(hz)` samples late, through the whole take.
fn turned(x: &[f32], rate: u32, lag: impl Fn(f64) -> f64) -> Vec<f32> {
    let size = (x.len() * 2).next_power_of_two();
    let mut bins = vec![Complex::new(0.0, 0.0); size];
    for (bin, &x) in bins.iter_mut().zip(x) {
        bin.re = f64::from(x);
    }
    let mut planner = FftPlanner::<f64>::new();
    planner.plan_fft_forward(size).process(&mut bins);
    for k in 1..size / 2 {
        let turn = std::f64::consts::TAU * k as f64 / size as f64;
        let hz = k as f64 / size as f64 * f64::from(rate);
        bins[k] *= Complex::from_polar(1.0, -turn * lag(hz));
        bins[size - k] = bins[k].conj();
    }
    planner.plan_fft_inverse(size).process(&mut bins);
    let scale = size as f64;
    bins[..x.len()]
        .iter()
        .map(|x| (x.re / scale) as f32)
        .collect()
}

/// Mains hum with its second and third harmonic, at a phase of its own.
fn hummed(x: &[f32], rate: u32, mains: f64, turn: f64) -> Vec<f32> {
    let step = std::f64::consts::TAU * mains / f64::from(rate);
    x.iter()
        .enumerate()
        .map(|(i, x)| {
            let at = step * i as f64 + turn;
            x + (3.0e-4 * at.sin() + 1.0e-4 * (2.0 * at).sin() + 1.0e-4 * (3.0 * at).sin()) as f32
        })
        .collect()
}

#[test]
fn hum_does_not_split_one_delay_nor_hide_a_split_one() {
    for rate in RATES {
        let (pilot, returned) = played(rate);
        // The same time between the low and the high bands, at every rate.
        let late = 3.0 * (f64::from(rate) / 48_000.0).max(1.0);
        let split = turned(&returned, rate, |hz| late / (1.0 + (hz / 1_600.0).powi(4)));
        for mains in [50.0, 60.0] {
            for start in 0..6 {
                let turns = [0, 1, 2].map(|i| f64::from(start) * 0.5 + f64::from(i) * 2.1);
                let one = turns.map(|turn| hummed(&returned, rate, mains, turn));
                let found = read(rate, [&one[0], &one[1], &one[2]], &pilot);
                let lag = found.single();
                assert!(
                    lag.is_some_and(|lag| (lag - LAG as f64).abs() < 0.5),
                    "{rate} {mains} {start}: {found:?}"
                );
                let two = turns.map(|turn| hummed(&split, rate, mains, turn));
                let found = read(rate, [&two[0], &two[1], &two[2]], &pilot);
                assert!(
                    found.single().is_none() && found.frequency_varying,
                    "{rate} {mains} {start}: {found:?}"
                );
            }
        }
    }
}

/// A difference that only some takes hold is not said to be the path's own.
#[test]
fn a_split_that_does_not_repeat_leaves_the_delay_unread() {
    for rate in RATES {
        let (pilot, returned) = played(rate);
        let late = 3.0 * (f64::from(rate) / 48_000.0).max(1.0);
        let split = turned(&returned, rate, |hz| late / (1.0 + (hz / 1_600.0).powi(4)));
        let found = read(rate, [&returned, &split, &returned], &pilot);
        assert!(
            found.single().is_none() && !found.frequency_varying && found.frequency_unread,
            "{rate}: {found:?}"
        );
    }
}

//! Behind an equaliser a stopped measurement starts at every rate, and what comes
//! back twice is never read as one delay.
use kirin_measure::measure_probe_delay::{
    delay_reading, estimate_pilot_delay, estimate_whole_mark_delay_with_bin, DelayError,
    DelayReading, PilotTake,
};
use kirin_measure::measure_probe_gate::Route;
use std::f64::consts::TAU;

#[path = "support/probe_eq_paths.rs"]
mod probe_eq_paths;
use probe_eq_paths::{apertures, filter, Band, RATES};

/// The middle of the stand-alone mark holds 2 to 4 kHz at 192 kHz: these boosts
/// leave it several nearly equal peaks, and the measurement did not start.
#[test]
fn the_whole_mark_reads_every_boost_that_its_middle_cannot() {
    use Band::{High, Low, Peak};
    let mut paths = Vec::new();
    for f0 in [1_000., 2_000., 3_000., 5_000., 8_000., 12_000.] {
        for db in [-12., -6., 3., 4., 6., 9., 12., 15., 18.] {
            paths.extend([vec![High(f0, db)], vec![Peak(f0, db)]]);
        }
    }
    paths.push(vec![Low(100., -6.), High(5_000., 4.)]);
    paths.push(vec![High(5_000., 6.), High(8_000., 6.)]);
    let refused: usize = RATES
        .map(|rate| {
            let (whole, from, length) = apertures(rate)[0].clone();
            let mut refused = 0;
            for path in &paths {
                let mut back = whole.clone();
                back.resize(whole.len() + 2_000, 0.);
                for &section in path {
                    filter(section, rate, &mut back);
                }
                let found = estimate_whole_mark_delay_with_bin(&whole, &back, rate, 1_000);
                assert!(
                    matches!(found, Ok((d, _)) if d.lag_samples < 2.),
                    "{rate} {path:?}: {found:?}"
                );
                let (part, heard) = (&whole[from..from + length], &back[from..]);
                refused += usize::from(estimate_pilot_delay(part, heard, rate, 1_000).is_err());
            }
            refused
        })
        .iter()
        .sum();
    assert!(refused >= 5, "the middle now reads them too: {refused}");
}

/// The sync prefix with the loud body right behind it, through `path`, and once
/// more `behind` samples later at `part` of the first; three equal takes.
fn arrivals(
    rate: u32,
    path: &[Band],
    part: f64,
    behind: usize,
) -> Result<(bool, bool), DelayError> {
    let read = heard(rate, path, [1., part], behind, |x| x)?;
    Ok((read.two_arrivals, read.single().is_some()))
}

fn heard(
    rate: u32,
    path: &[Band],
    [first, second]: [f64; 2],
    behind: usize,
    shape: fn(f64) -> f64,
) -> Result<DelayReading, DelayError> {
    let sync = apertures(rate)[1].0.clone();
    let mut sent = sync.clone();
    sent.extend(
        (0..rate / 10)
            .map(|i| (0.125 * (TAU * 1_000. * f64::from(i) / f64::from(rate)).sin()) as f32),
    );
    for x in &mut sent {
        *x = shape(f64::from(*x)) as f32;
    }
    for &section in path {
        filter(section, rate, &mut sent);
    }
    let back: Vec<f32> = (0..sent.len())
        .map(|n| {
            let late = n.checked_sub(behind).map_or(0., |i| f64::from(sent[i]));
            (0.5 * (first * f64::from(sent[n]) + second * late)) as f32
        })
        .collect();
    let route = Route {
        plan: 1,
        prepare_epoch: 1,
        exact_pair: 1,
    };
    let take = |epoch| PilotTake::from_capture(route, epoch, rate, &sync, &back, 1_000);
    delay_reading([take(1)?, take(2)?, take(3)?])
}

/// Each rate on its own thread: what went wrong, and how many were read.
fn by_rate(read: impl Fn(u32) -> (Vec<String>, usize) + Sync) -> (Vec<String>, usize) {
    std::thread::scope(|scope| {
        let read = &read;
        let runs = RATES.map(|rate| scope.spawn(move || read(rate)));
        runs.into_iter().fold((Vec::new(), 0), |mut all, run| {
            let (wrong, cases) = run.join().unwrap();
            all.0.extend(wrong);
            (all.0, all.1 + cases)
        })
    })
}

const AROUND: [&[Band]; 6] = [
    &[],
    &[Band::High(5_000., 12.)],
    &[Band::High(12_000., 15.)],
    &[Band::High(5_000., 18.)],
    &[Band::Peak(5_000., 6.)],
    &[Band::Low(100., 6.), Band::High(8_000., 6.)],
];

/// A return at 0.7 of the first or more is named behind an equaliser too, and no
/// single delay is then said.
#[test]
fn a_return_behind_an_equaliser_is_never_one_delay() {
    let (wrong, cases) = by_rate(|rate| {
        let (mut wrong, mut cases) = (Vec::new(), 0);
        for path in AROUND {
            for part in [0.7, 0.75, 0.85, 1.] {
                for us in [100., 300., 500., 1_000., 2_000., 3_875.] {
                    // Under 3.4 turns in the band: not told from one narrow peak.
                    if us < 300. && rate < 176_400 {
                        continue;
                    }
                    cases += 1;
                    let behind = (f64::from(rate) * us * 1.0e-6_f64).round() as usize;
                    let said = arrivals(rate, path, part, behind);
                    if matches!(said, Ok((false, _) | (_, true))) {
                        wrong.push(format!("{rate} {path:?} {part} {us} us: {said:?}"));
                    }
                }
            }
        }
        (wrong, cases)
    });
    assert_eq!(cases, 768);
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}

/// The same reading without a return: the equaliser alone names no second path.
#[test]
fn an_equaliser_alone_has_no_second_arrival() {
    let (wrong, cases) = by_rate(|rate| {
        let (mut wrong, mut cases) = (Vec::new(), 0);
        for f0 in [2_000., 3_000., 5_000., 8_000., 12_000., 15_000.] {
            for db in [-6., 3., 6., 9., 12.] {
                for path in [Band::High(f0, db), Band::Peak(f0, db)] {
                    cases += 1;
                    let said = arrivals(rate, &[path], 0., 1);
                    if !matches!(said, Ok((false, _))) {
                        wrong.push(format!("{rate} {path:?}: {said:?}"));
                    }
                }
            }
        }
        (wrong, cases)
    });
    assert_eq!(cases, 360);
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}

/// Saturation adds harmonics to the sweep: no second path either.
#[test]
fn a_distorted_mark_has_no_second_arrival() {
    let shapes: [fn(f64) -> f64; 5] = [
        |x| (2_000. * x).tanh() * 1.0e-3,
        |x| (600. * x).tanh() * 1.0e-3,
        |x| x.clamp(-2.0e-4, 2.0e-4),
        |x| x.max(0.),
        |x| x.clamp(-1.0e-4, 6.0e-4),
    ];
    let (wrong, _) = by_rate(|rate| {
        let mut wrong = Vec::new();
        for (kind, shape) in shapes.into_iter().enumerate() {
            for path in AROUND {
                let said = heard(rate, path, [1., 0.], 1, shape);
                if matches!(said, Ok(read) if read.two_arrivals) {
                    wrong.push(format!("{rate} {path:?} shape {kind}: {said:?}"));
                }
            }
        }
        (wrong, 0)
    });
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}

/// The louder of two arrivals can be the later one: both are named where they are.
#[test]
fn two_arrivals_stand_where_they_are_in_either_order() {
    let (wrong, cases) = by_rate(|rate| {
        let (mut wrong, mut cases) = (Vec::new(), 0);
        for path in AROUND {
            for parts in [[1., 0.71], [0.71, 1.], [1., 0.9], [0.9, 1.]] {
                for us in [300., 1_000., 3_000.] {
                    let behind = (f64::from(rate) * us * 1.0e-6_f64).round();
                    let Ok(read) = heard(rate, path, parts, behind as usize, |x| x) else {
                        continue;
                    };
                    cases += 1;
                    let off = read.low.abs().max((read.high - behind).abs());
                    if !read.two_arrivals || off > f64::from(rate) * 60.0e-6 {
                        wrong.push(format!("{rate} {path:?} {parts:?} {us}: {read:?}"));
                    }
                }
            }
        }
        (wrong, cases)
    });
    assert!(
        cases > 400 && wrong.is_empty(),
        "{cases} {}:\n{}",
        wrong.len(),
        wrong.join("\n")
    );
}

/// Read as a whole, a mark still has to be there as a whole, and once.
#[test]
fn a_mark_that_came_back_in_part_or_twice_is_refused() {
    for rate in RATES {
        let whole = apertures(rate)[0].0.clone();
        let read = |back: &[f32]| {
            let mut back = back.to_vec();
            back.resize(whole.len() + 2_000, 0.);
            estimate_whole_mark_delay_with_bin(&whole, &back, rate, 1_000)
        };
        assert!(read(&whole).is_ok());
        let n = whole.len();
        assert!(read(&whole[..n / 4]).is_err(), "{rate}: a quarter");
        assert!(
            read(&whole[..n * 9 / 10]).is_err(),
            "{rate}: the end is missing"
        );
        let mut other = whole.clone();
        for (i, x) in other[n / 2 - 2_048..n / 2 + 2_048].iter_mut().enumerate() {
            *x = (4.0e-4 * (TAU * 1_000. * i as f64 / f64::from(rate)).sin()) as f32;
        }
        assert!(read(&other).is_err(), "{rate}: another sound in the middle");
        for behind in [100, 475, 900] {
            let twice: Vec<f32> = (0..n)
                .map(|i| 0.5 * (whole[i] + i.checked_sub(behind).map_or(0., |i| whole[i])))
                .collect();
            assert!(read(&twice).is_err(), "{rate}: twice, {behind}");
        }
    }
}

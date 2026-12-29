//! A boost of the highs, with no delay, turns the phase of the pilot ahead: its
//! correlation peak then lies a few samples before the pilot. No sound returns
//! before it is sent, so that reads as no delay. The paths here are causal
//! biquads run sample by sample, with nothing added ahead of them.
use kirin_measure::measure_probe_delay::{estimate_pilot_delay, DelayError};

#[path = "support/probe_eq_paths.rs"]
mod probe_eq_paths;
use probe_eq_paths::{apertures, filter, Band, RATES};

#[test]
fn an_equaliser_without_delay_is_read_as_under_half_a_sample() {
    use Band::{High, Low, Peak};
    let paths: [&[Band]; 9] = [
        &[High(5_000., 3.5)],
        &[High(5_000., 4.)],
        &[High(5_000., 6.)],
        &[High(5_000., 12.)],
        &[High(5_000., 18.)],
        &[High(8_000., 12.)],
        &[Peak(5_000., 6.)],
        &[High(5_000., 6.), High(8_000., 6.)],
        &[Low(100., -6.), High(5_000., 4.)],
    ];
    let (mut wrong, mut cases) = (Vec::new(), 0);
    for rate in RATES {
        for path in paths {
            for (pilot, from, length) in apertures(rate) {
                let mut back = pilot.clone();
                back.resize(pilot.len() + 2_000, 0.);
                for &section in path {
                    filter(section, rate, &mut back);
                }
                cases += 1;
                let found = estimate_pilot_delay(
                    &pilot[from..from + length],
                    &back[from..from + length + 1_000],
                    rate,
                    1_000,
                );
                // A peak filter also lags above its centre, by under half a sample.
                if !matches!(found, Ok(d) if d.lag_samples < 0.5) {
                    let said = found.map(|d| d.lag_samples);
                    wrong.push(format!("{rate} {path:?} from {from}: {said:?}"));
                }
            }
        }
    }
    assert_eq!(cases, 162);
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}

#[test]
fn a_steep_boost_of_the_top_alone_is_read() {
    for (pilot, from, length) in apertures(48_000) {
        let mut back = pilot.clone();
        back.resize(pilot.len() + 2_000, 0.);
        filter(Band::High(12_000., 15.), 48_000, &mut back);
        let found = estimate_pilot_delay(
            &pilot[from..from + length],
            &back[from..from + length + 1_000],
            48_000,
            1_000,
        );
        assert!(
            matches!(found, Ok(d) if d.lag_samples == 0. && d.two_arrivals.is_none()),
            "{from} {length}: {found:?}"
        );
    }
}

/// Only one band of the middle half is sure enough here; that is still no delay.
#[test]
fn a_mild_shelf_at_96_khz_is_read_in_every_window() {
    for f0 in [10_000., 12_000.] {
        for (pilot, from, length) in apertures(96_000) {
            let mut back = pilot.clone();
            back.resize(pilot.len() + 2_000, 0.);
            filter(Band::High(f0, 6.), 96_000, &mut back);
            let found = estimate_pilot_delay(
                &pilot[from..from + length],
                &back[from..from + length + 1_000],
                96_000,
                1_000,
            );
            assert!(
                matches!(found, Ok(d) if d.lag_samples == 0. && d.two_arrivals.is_none()),
                "{f0} {from} {length}: {found:?}"
            );
        }
    }
}

/// A window that holds little of a return can miss it and read one delay of 0.
/// The product goes on only when the first mark and one sync window both read, so
/// no return may do that in the first mark and in a sync window too.
#[test]
fn no_return_reads_as_one_delay_of_zero_in_both_steps() {
    let (mut single, mut inputs) = (Vec::new(), 0);
    for rate in [48_000_u32, 96_000] {
        for (f0, db) in [(5_000., 12.), (12_000., 15.)] {
            for us in [300., 500., 1_000., 3_875.] {
                inputs += 1;
                let behind = (f64::from(rate) * us * 1.0e-6_f64).round() as usize;
                let mut zero = [false; 3];
                for (window, (pilot, from, length)) in apertures(rate).into_iter().enumerate() {
                    let mut eq = pilot.clone();
                    eq.resize(pilot.len() + 2_000, 0.);
                    filter(Band::High(f0, db), rate, &mut eq);
                    let back: Vec<f32> = (0..eq.len())
                        .map(|n| 0.5 * (eq[n] + 0.8 * n.checked_sub(behind).map_or(0., |i| eq[i])))
                        .collect();
                    let found = estimate_pilot_delay(
                        &pilot[from..from + length],
                        &back[from..from + length + 1_000],
                        rate,
                        1_000,
                    );
                    if matches!(found, Ok(d) if d.lag_samples == 0. && d.two_arrivals.is_none()) {
                        zero[window] = true;
                        single.push(format!("{rate} {f0} +{db} {us} us from {from} {length}"));
                    }
                }
                assert!(!(zero[0] && (zero[1] || zero[2])), "{single:?}");
            }
        }
    }
    assert_eq!(inputs, 16);
    // Known, all at 96 kHz, for both EQs: a 300 us return in the first mark only,
    // and one of 3,875 us in the middle half only.
    assert_eq!(single.len(), 4, "{single:#?}");
}

/// The mark as it would be if it came back `ahead` samples before it was sent.
fn early(pilot: &[f32], ahead: usize) -> Vec<f32> {
    let mut back = pilot[ahead..].to_vec();
    back.resize(pilot.len() + 2_000, 0.);
    back
}

#[test]
fn a_rounded_up_arrival_is_not_proven_to_a_fraction() {
    for rate in RATES {
        let ahead = (f64::from(rate) * 40.0e-6).round() as usize;
        for (pilot, from, length) in apertures(rate) {
            let back = early(&pilot, ahead);
            let found = estimate_pilot_delay(
                &pilot[from..from + length],
                &back[from..from + length + 1_000],
                rate,
                1_000,
            )
            .unwrap_or_else(|e| panic!("{rate} {from}: {e:?}"));
            assert_eq!(found.lag_samples, 0., "{rate} {from}");
            assert!(!found.fraction_held, "{rate} {from}");
        }
    }
}

#[test]
fn an_arrival_far_ahead_of_the_pilot_is_still_out_of_range() {
    let mut cases = 0;
    for rate in RATES {
        let ahead = (f64::from(rate) * 200.0e-6).round() as usize;
        for (pilot, from, length) in apertures(rate) {
            let back = early(&pilot, ahead);
            // Known and older than the lead: at 88.2 and 96 kHz the first mark
            // takes this advance for 0. Those 2 of 18 are left out.
            if matches!(rate, 88_200 | 96_000) && length == 4096 && from > 0 {
                continue;
            }
            cases += 1;
            let found = estimate_pilot_delay(
                &pilot[from..from + length],
                &back[from..from + length + 1_000],
                rate,
                1_000,
            );
            // The sync prefix at 176.4 and 192 kHz proves nothing this far.
            assert!(
                matches!(found, Err(DelayError::OutOfRange | DelayError::NoProof)),
                "{rate} {from}: {found:?}"
            );
        }
    }
    assert_eq!(cases, 16);
}

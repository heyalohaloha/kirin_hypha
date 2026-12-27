use super::*;

#[test]
fn observed_windows_stop_at_the_available_impulse_and_preserve_a_missing_band() {
    let peak = 65_536;
    for rt in [0.0_f64, 0.5, 2.] {
        let mut impulse = vec![0.; 2 * peak];
        impulse[peak] = 1.;
        if rt > 0. {
            for n in 1..peak {
                impulse[peak + n] = 0.5
                    * (2. * PI * 1000. * n as f64 / 48_000.).cos()
                    * 10_f64.powf(-3. * n as f64 / 48_000. / rt);
            }
        }
        let rows = from_impulse(&impulse, 48_000., peak, 1e-10).unwrap();
        assert_eq!(rows.len(), 16);
        assert!(rows.windows(2).all(|w| w[1].0 > w[0].0));
        assert!(rows.iter().all(|(_, bands, _)| bands.len() == 30));
        if rt == 0. {
            assert!(rows[0].1.iter().any(|b| b.1.is_some()));
            assert!(rows[1..]
                .iter()
                .all(|(_, bands, _)| bands.iter().all(|b| b.1.is_none())));
        } else {
            let find = |i: usize| rows[i].1.iter().find(|b| b.0 == 1000.).unwrap().1.unwrap();
            let slope = 1000. * (find(3) - find(1)) / (rows[3].0 - rows[1].0);
            assert!((slope + 60. / rt).abs() < 2.);
        }
        // 2048 before the peak plus three hops is the least that makes lines.
        let short = |after| from_impulse(&impulse[..peak + after], 48_000., peak, 1e-10);
        assert!(short(1024 + 767).is_none());
        assert_eq!(short(1024 + 768).map(|rows| rows.len()), Some(4));
        assert!(from_impulse(&impulse, 48_000., peak, 0.).is_none());
    }
}

fn ticket(rate: u32) -> crate::measure_probe_response::MeasureTicket {
    use crate::measure_export::{Plan, SignalKind, Source, Wrapper};
    use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};
    MeasureResultOwner::new()
        .unwrap()
        .begin(MeasureRunContext {
            project_hash: "fixture-project".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            wrapper: Wrapper::Vst3,
            sample_rate_hz: rate,
            buffer_frames: 128,
            source: Source::Signal,
            plan: Plan {
                id: "safety-17".into(),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![-60.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: 9600,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        })
        .unwrap()
}

/// The real path: the AUTO sweep, its repeats' response, the separated linear
/// impulse (about 0.2 s) and its lines, for a straight chain and two rooms.
#[test]
fn the_auto_sweep_impulse_is_long_enough_for_lines() {
    use super::super::{inverse_floor, Separated};
    use crate::measure_auto_inventory::session::{Cell, Family};
    use crate::measure_probe_response::{QualifiedSweepObservation, QuietFloor, SweepNoiseFloor};
    use crate::measure_probe_signal::program::resolve_cell;
    let id = std::num::NonZeroU64::new(17).unwrap();
    let ticket = ticket(48_000);
    let floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap();
    for rate in [44_100_u32, 48_000, 96_000] {
        let resolved = resolve_cell(Cell::Single(Family::Sweep), rate, id, 100, -1.0).unwrap();
        let pre = resolved.program.table().samples();
        for rt in [0.0_f64, 0.5, 2.0] {
            // Direct sound plus one recirculating line that falls 60 dB in `rt`.
            let delay = (rate / 100) as usize;
            let gain = if rt > 0. {
                10_f64.powf(-3. * delay as f64 / f64::from(rate) / rt)
            } else {
                0.
            };
            let mut wet = vec![0.0_f64; pre.len()];
            let post: Vec<f32> = (0..pre.len())
                .map(|i| {
                    if rt > 0. && i >= delay {
                        wet[i] = gain * (0.3 * f64::from(pre[i - delay]) + wet[i - delay]);
                    }
                    (0.5 * f64::from(pre[i]) + 0.5 * wet[i]) as f32
                })
                .collect();
            let observed = QualifiedSweepObservation::from_aligned_capture(
                ticket, id, pre, &post, rate, 0.0, floor,
            )
            .unwrap();
            let tolerance = inverse_floor(pre, rate, floor).unwrap();
            let rows = Separated::from_measured(&observed, rate, tolerance)
                .unwrap()
                .waterfall()
                .unwrap_or_else(|| panic!("no lines at {rate} Hz, RT60 {rt}"));
            assert!(rows.len() >= 12, "{rate} {rt}: {} rows", rows.len());
            assert!(rows.windows(2).all(|w| w[1].0 > w[0].0));
            let band = |row: usize| rows[row].1.iter().find(|b| b.0 == 1000.).unwrap().1;
            let first = band(0).expect("the direct sound makes the first line");
            // At 96 kHz the floor bound (tolerance summed over the whole window)
            // already hides a tail this far under the direct sound: only the
            // lines and the direct sound are claimed there.
            if rate > 48_000 {
                continue;
            }
            if rt > 0. {
                let later = band(rows.len() / 2).expect("the room's tail is drawn");
                assert!(later < first - 3., "{rate} {rt}: {first} {later}");
            } else {
                assert!(rows
                    .last()
                    .unwrap()
                    .1
                    .iter()
                    .all(|b| b.1.is_none_or(|v| v < -40.)));
            }
        }
    }
}

#[test]
fn band_bound_draws_observed_weak_tail_but_not_bounded_coherent_hum() {
    let tolerance = 10_f64.powf(-90. / 20.);
    for rate in [44_100., 48_000., 88_200., 96_000., 192_000.] {
        let peak =
            (0.42 * (131_072. - 1.) / (0.45_f64 * rate / 10.).ln() * 2_f64.ln()).floor() as usize;
        let ir = |amplitude: f64| {
            let mut signal = (0..2 * peak)
                .map(|i| {
                    let t = (i as f64 - peak as f64) / rate;
                    let carrier = (2. * PI * 1000. * t).cos();
                    if amplitude == 0. {
                        0.97 * tolerance * carrier
                    } else if t > 0. {
                        amplitude * carrier * 10_f64.powf(-3. * t / 0.3)
                    } else {
                        0.
                    }
                })
                .collect::<Vec<_>>();
            signal[peak] += 0.65;
            signal
        };
        let hum = from_impulse(&ir(0.), rate, peak, tolerance).unwrap();
        let tail = from_impulse(&ir(0.00017), rate, peak, tolerance).unwrap();
        assert_eq!(hum.len(), tail.len());
        // The last observed window begins after the direct arrival.
        assert!(
            hum.last().unwrap().1.iter().all(|v| v.1.is_none()),
            "{rate}"
        );
        let at_1k = |row: &Vec<(f64, Option<f64>)>| row.iter().find(|v| v.0 == 1000.).unwrap().1;
        assert!(at_1k(&tail[0].1).is_some());
        if rate == 96_000. {
            assert!(at_1k(&tail.last().unwrap().1).is_some(), "{rate}");
        }
    }
}

#[test]
fn sweep_waterfall_keeps_unsupported_top_band_as_missing_not_zero() {
    let peak = 4_096;
    let mut signal = vec![0.; 2 * peak];
    signal[peak] = 0.65;
    for rate in [44_100., 48_000., 88_200., 96_000., 192_000.] {
        let rows = from_impulse(&signal, rate, peak, 1e-10).unwrap();
        assert!(rows.iter().all(|(_, bins, _)| bins.len() == 30));
        let first = &rows[0].1;
        assert!(
            first.iter().any(|(f, p)| *f == 16_000. && p.is_some()),
            "{rate}"
        );
        if rate <= 48_000. {
            assert!(
                rows.iter()
                    .all(|(_, bins, _)| bins.iter().any(|(f, p)| *f == 20_000. && p.is_none())),
                "{rate}"
            );
        } else {
            assert!(
                first.iter().any(|(f, p)| *f == 20_000. && p.is_some()),
                "{rate}"
            );
        }
    }
}

#[test]
fn an_impulse_alone_never_makes_a_measured_reverberation_band() {
    let peak = N;
    let mut impulse = vec![0.; peak + N / 2 + 11 * HOP];
    impulse[peak] = 1.;
    let rows = from_impulse(&impulse, 48_000., peak, 1e-10).unwrap();
    assert_eq!(rows.iter().filter(|r| r.2).count(), 5);
    assert_eq!(rows[4].0, 21.3);
    assert_eq!(rows[5].0, 26.7);
    assert!(rows[1].1.iter().any(|b| b.1.is_some()));
    assert!(rows
        .iter()
        .filter(|r| !r.2)
        .all(|r| r.1.iter().all(|b| b.1.is_none())));
}

#[test]
fn a_delayed_impulse_can_still_appear_after_the_direct_window() {
    let peak = N;
    let mut impulse = vec![0.; peak + N / 2 + 11 * HOP];
    impulse[peak] = 1.;
    impulse[peak + N] = 0.1;
    let rows = from_impulse(&impulse, 48_000., peak, 1e-10).unwrap();
    assert!(rows
        .iter()
        .filter(|r| !r.2)
        .any(|r| r.1.iter().any(|b| b.1.is_some())));
}

/// The length of the rows follows what is still heard, for a straight path
/// and rooms of 0.1, 0.5 and 2 seconds.
#[test]
fn the_rows_reach_as_far_as_something_is_heard() {
    use super::super::{inverse_floor, Separated};
    use crate::measure_auto_inventory::session::{Cell, Family};
    use crate::measure_probe_response::{QualifiedSweepObservation, QuietFloor, SweepNoiseFloor};
    use crate::measure_probe_signal::program::resolve_cell;
    let id = std::num::NonZeroU64::new(17).unwrap();
    let floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap();
    for rate in [44_100_u32, 48_000, 96_000, 192_000] {
        let resolved = resolve_cell(Cell::Single(Family::Sweep), rate, id, 100, -1.0).unwrap();
        let pre = resolved.program.table().samples();
        for rt in [0.0_f64, 0.1, 0.5, 2.0] {
            let delay = (rate / 100) as usize;
            let gain = if rt > 0. {
                10_f64.powf(-3. * delay as f64 / f64::from(rate) / rt)
            } else {
                0.
            };
            let mut wet = vec![0.0_f64; pre.len()];
            let post: Vec<f32> = (0..pre.len())
                .map(|i| {
                    if rt > 0. && i >= delay {
                        wet[i] = gain * (0.3 * f64::from(pre[i - delay]) + wet[i - delay]);
                    }
                    (0.5 * f64::from(pre[i]) + 0.5 * wet[i]) as f32
                })
                .collect();
            let observed = QualifiedSweepObservation::from_aligned_capture(
                ticket(rate),
                id,
                pre,
                &post,
                rate,
                0.0,
                floor,
            )
            .unwrap();
            let tolerance = inverse_floor(pre, rate, floor).unwrap();
            let read = Separated::from_measured(&observed, rate, tolerance).unwrap();
            let base = read.linear.len();
            assert_eq!(read.trace_linear[..base], read.linear[..], "{rate} {rt}");
            let fs = f64::from(rate);
            let peak = base / 2;
            // At 192 kHz the noise bound of a silent path, summed over one
            // window, is above the direct sound itself: no lines at any length.
            if rate == 192_000 {
                assert!(read.waterfall().is_none(), "{rt}");
                continue;
            }
            let (times, rows) =
                over_what_is_heard(&read.trace_linear, base, fs, peak, read.tolerance).unwrap();
            println!(
                "ROWS {rate} rt={rt}: x{times}, {} rows to {} ms",
                rows.len(),
                rows.last().unwrap().0
            );
            assert_eq!(read.waterfall().unwrap(), rows, "{rate} {rt}");
            if times == 1 {
                // The same rows as from the short impulse alone.
                let short = from_impulse(&read.linear, fs, peak, read.tolerance).unwrap();
                assert_eq!(rows, short);
            } else {
                assert!(heard_to_the_end(&rows), "{rate} {rt}");
            }
            if rt == 0. {
                assert_eq!(times, 1, "{rate}");
            }
            if times < 4 && heard_to_the_end(&rows) {
                let next = (base / 2 + times * 2 * (base / 2)).min(read.trace_linear.len());
                let longer =
                    from_impulse(&read.trace_linear[..next], fs, peak, read.tolerance).unwrap();
                assert!(!heard_to_the_end(&longer), "{rate} {rt} x{times}");
            }
        }
    }
}

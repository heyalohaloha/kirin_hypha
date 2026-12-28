use super::*;
use crate::measure_export::{Plan, SignalKind, Source, Wrapper};
use crate::measure_probe_response::ResponseBin;
use crate::measure_probe_response::{
    pink::PinkBin, summarize_qualified_sweep_repeats, PhaseBasis, QualifiedSweepObservation,
};
use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};
use std::num::NonZeroU64;
fn owner(rate: u32) -> crate::measure_result_owner::MeasureTicket {
    MeasureResultOwner::new()
        .unwrap()
        .begin(MeasureRunContext {
            project_hash: "dense-test".into(),
            pre_instance_id: "pre".into(),
            post_instance_id: "post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: rate,
            buffer_frames: 512,
            source: Source::Signal,
            plan: Plan {
                id: "dense".into(),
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
#[test]
fn qualified_dense_identity_and_gaps() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let ticket = owner(rate);
        let n = super::super::RESPONSE_FRAMES as usize;
        let bins = (0..=n / 2)
            .map(|i| ResponseBin {
                hz: i as f64 * f64::from(rate) / n as f64,
                gain_db: Some(0.),
                phase_radians: Some(0.),
                group_delay_seconds: Some(0.),
            })
            .collect::<Vec<_>>();
        let mut takes = [1, 2, 3].map(|id| QualifiedSweepObservation {
            ticket,
            capture_id: NonZeroU64::new(id).unwrap(),
            rate,
            basis: PhaseBasis::Aligned { delay_samples: 0. },
            source_digest: [1; 32],
            bins: bins.clone(),
            legacy_resolved: [true; 31],
            legacy_tail_cut: [false; 31],
            added: Vec::new(),
            dense: from_record(
                &super::super::LinearRecord::identity_for_test(f64::from(rate)),
                &bins,
                f64::from(rate),
                &[Some(false); DENSE_COUNT],
            ),
            aligned: None,
        });
        let gains = summarize_qualified_sweep_repeats(ticket, takes.each_ref()).unwrap();
        let mut points = from_qualified(ticket, &takes, &gains, rate).unwrap();
        assert_eq!(points.len(), 241);
        assert_eq!(
            (points[0].nominal_hz, points[240].nominal_hz),
            (20., 20000.)
        );
        let mut pink = PinkResponse {
            ticket,
            capture: [4, 5, 6].map(|id| NonZeroU64::new(id).unwrap()),
            bins: (20..=20000)
                .map(|hz| PinkBin {
                    hz,
                    coherence: Some(1.),
                    h1: Some((0., 0.)),
                })
                .collect(),
            display: Box::new([]),
        };
        apply_pink(&mut points, &pink);
        assert!(points
            .iter()
            .filter(|p| p.gain_db.is_some())
            .all(|p| p.gain_db == Some(0.) && p.coherence == Some(1.)));
        pink.bins
            .iter_mut()
            .find(|b| b.hz == 1000)
            .unwrap()
            .coherence = Some(0.89);
        let mut bad = from_qualified(ticket, &takes, &gains, rate).unwrap();
        apply_pink(&mut bad, &pink);
        assert!(bad
            .iter()
            .filter(|p| p.lo_hz.floor() <= 1000. && p.hi_hz.ceil() >= 1000.)
            .all(|p| p.gain_db.is_none() && p.coherence.is_none()));
        takes[1].source_digest = [2; 32];
        assert!(from_qualified(ticket, &takes, &gains, rate).is_none());
    }
}

#[test]
fn shared_window_identity() {
    for rate in [44100., 48000., 88200., 96000., 176400., 192000.] {
        let r = super::super::LinearRecord::identity_for_test(rate);
        let windows = r.apertures().unwrap();
        for hz in [20., 63., 1000., 10000.] {
            let (h, delay) = r.read(&windows.long, hz).unwrap();
            assert!((h.re - 1.).abs() < 1e-12 && h.im.abs() < 1e-12);
            assert!(delay.unwrap().abs() < 1e-12);
            assert_eq!(r.resolved(&windows, hz, [hz, hz]), Some(true));
        }
    }
}

#[test]
fn pink_direct_31_5_and_range_observation() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        use crate::measure_probe_response::pink::{pink_response, PinkInput};
        let ticket = owner(rate);
        use crate::measure_probe_signal::{Probe, ProbePlan};
        let source = ProbePlan {
            rate_hz: rate,
            seed: 18101,
            sync_peak_dbfs: None,
            probe: Probe::Pink {
                frames: 4 * rate,
                peak_dbfs: -18.,
            },
        }
        .build_offline()
        .unwrap();
        let x = source.samples().to_vec();
        let returned = [-3_f64, 0., 3.].map(|db| {
            x.iter()
                .map(|&v| v * 10_f64.powf(db / 20.) as f32)
                .collect::<Vec<_>>()
        });
        let takes = [0, 1, 2].map(|i| PinkInput {
            ticket,
            capture: NonZeroU64::new(i as u64 + 1).unwrap(),
            pre: &x,
            post: &returned[i],
            lag_samples: 0.,
        });
        let r = pink_response(takes, rate)
            .unwrap()
            .display_point(31.5)
            .unwrap();
        let (lo, hi) = r.gain_range.unwrap();
        assert!((lo + 3.).abs() < 0.1 && (hi - 3.).abs() < 0.1 && r.h1.is_none());
    }
}

/// The shared windows save time only: every number equals a read that makes its
/// windows again for each point and judges all three frequencies there.
#[test]
fn shared_windows_change_no_bit() {
    use rustfft::num_complex::Complex;
    let n = super::super::RESPONSE_FRAMES as usize;
    for (rate, echo) in [(48_000_u32, 20_000_usize), (44_100, 30_000), (192_000, 700)] {
        let fs = f64::from(rate);
        let limit = 0.45 * fs;
        let before = (0.42 * (n - 1) as f64 / (limit / 10.).ln() * 2_f64.ln()).floor() as usize;
        let mut spectrum = vec![Complex::<f64>::default(); n];
        for i in 1..n / 2 {
            let hz = i as f64 * fs / n as f64;
            let band = super::super::Separated::band_weight(hz, limit);
            // A late echo of the low end only: some points settle, some do not.
            let late = 0.05 / (1. + (hz / 500.).powi(2));
            let turn = -std::f64::consts::TAU * (i * echo % n) as f64 / n as f64;
            let v = (Complex::from_polar(late, turn) + 1.) * band;
            spectrum[i] = v;
            spectrum[n - i] = v.conj();
        }
        let record =
            super::super::LinearRecord::from_spectrum(&spectrum, before, fs, limit, 1e-12).unwrap();
        let bins = (0..=n / 2)
            .map(|i| ResponseBin {
                hz: i as f64 * fs / n as f64,
                gain_db: Some(0.),
                phase_radians: Some(0.),
                group_delay_seconds: Some(0.),
            })
            .collect::<Vec<_>>();
        let seen = from_record(&record, &bins, fs, &[Some(false); DENSE_COUNT]);
        let (mut low, mut steady) = (0, 0);
        for i in (0..DENSE_COUNT).step_by(6) {
            let (h, delay) = record
                .read(&record.window().unwrap(), center(i))
                .map_or((None, None), |(h, d)| (Some(h), d));
            let resolved = record.resolved(
                &record.apertures().unwrap(),
                center(i),
                [
                    center(i.saturating_sub(1)),
                    center((i + 1).min(DENSE_COUNT - 1)),
                ],
            );
            let bits = |v: Option<f64>| v.map(f64::to_bits);
            assert_eq!(bits(seen[i].gain), bits(h.map(|h| 20. * h.norm().log10())));
            assert_eq!(bits(seen[i].delay), bits(delay));
            assert_eq!(seen[i].low, h.is_some() && resolved != Some(true));
            low += usize::from(seen[i].low);
            steady += usize::from(h.is_some() && !seen[i].low);
        }
        assert!(steady > 5 && (low > 5 || echo < 1000), "{low} {steady}");
    }
}

use super::*;

// N320: these are detached fixtures only. No running host, trial writer,
// callback, transport, mute, or authorization for an actual measurement.
#[test]
fn signal_n320_seven_marks_under_two_presses_reach_the_body() {
    use crate::measure_probe_signal::ProbeTable;

    let stages = [
        (1, -6000),
        (2, -4000),
        (3, -2000),
        (4, -1400),
        (5, -800),
        (6, -200),
        (7, 0),
    ];
    for rate in [44_100, 48_000, 96_000] {
        let mut s = ProbeStages::prepare(ROUTE, 0).unwrap();
        let mut prior = None;
        for (ordinal, db_centi) in stages {
            // Press 1 owns -60 and -40 dBFS, press 2 everything louder.
            let seq = if ordinal < 3 { 1 } else { 2 };
            if let Some(last) = prior {
                assert_eq!(
                    s.bind_adjacent_step(last, seq, Carry::TwoPresses),
                    ordinal != 3
                );
            }
            let trial = ready(&s);
            prior = Some(trial);
            assert_eq!((trial.ordinal, trial.peak_cdbfs), (ordinal, db_centi));
            let src = ProbeTable::safety_mark_offline(rate, db_centi).unwrap();
            assert_eq!(src.samples().len(), (rate / 5) as usize);
            assert_eq!(src.samples().len(), src.sync_frames());
            let peak = src.samples().iter().fold(0.0_f32, |p, v| p.max(v.abs()));
            let pre_db = 20.0 * f64::from(peak).log10();
            assert!((pre_db - f64::from(db_centi) / 100.0).abs() <= 0.002);
            // Detached exact 0.5 gain; the expected p-p ratio is independent
            // of stage amplitude and must not be copied from PRE/command level.
            let post_peak = src
                .samples()
                .iter()
                .fold(0.0_f32, |p, x| p.max((0.5 * x).abs()));
            let gain = (20.0 * (f64::from(post_peak) / f64::from(peak)).log10()) as f32;
            assert!((gain - (-6.020_6)).abs() <= 0.002);
            let witness = WitnessObservation::Quiet;
            let obs = VerdictEvidence {
                peak_gain_db: Some(gain),
                ..proof(trial)
            };
            assert!(s.begin_prepared_command(seq, trial));
            assert!(!s.conclude_product_write(obs, false, witness, seq));
            assert!(!s.conclude_product_write(obs, true, witness, seq + 1));
            assert!(s.conclude_product_write(obs, true, witness, seq));
            assert!(!s.conclude_product_write(obs, true, witness, seq));
            if ordinal < 7 {
                assert!(s.completed_trial().is_none());
            }
        }
        let last = s.completed_trial().unwrap();
        assert_eq!(last.ordinal, 7);
        assert_eq!(s.take_body_action(last, 1, RouteReview::RequirePress), None);
        let body = s.take_body_action(last, 2, RouteReview::RequirePress);
        assert_eq!(body.unwrap().get(), 2);
        assert_eq!(s.take_body_action(last, 2, RouteReview::RequirePress), None);
    }
}

#[test]
fn signal_n320_each_mark_distinguishes_leak_no_path_and_unverified_witness() {
    use WitnessObservation::{Heard, Quiet, Unsynchronised};
    for ordinal in 1..=7 {
        for (tag, reached, gain, reason) in [
            (Heard, Some(true), Some(0.0), Trip::Leak),
            (Quiet, Some(false), Some(0.0), Trip::NoPath),
            (Quiet, None, Some(0.0), Trip::StateUnknown),
            (Quiet, Some(true), Some(20.0), Trip::GainTooHigh),
        ] {
            let mut s = ProbeStages::prepare(ROUTE, 0).unwrap();
            for seq in 1..ordinal {
                let t = ready(&s);
                assert!(s.begin_prepared_command(seq, t));
                assert!(s.conclude_product_write(proof(t), true, Quiet, seq));
            }
            let t = ready(&s);
            let wrong = Trial {
                preparation: t.preparation + 1,
                ..t
            };
            assert!(!s.begin_prepared_command(ordinal, wrong));
            assert!(s.begin_prepared_command(ordinal, t));
            let evidence = VerdictEvidence {
                trial: t,
                reached_exact_post: reached,
                heard_by_other_instance: tag.measured_leak(),
                peak_gain_db: gain,
            };
            assert!(s.conclude_product_write(evidence, true, tag, ordinal));
            assert_eq!(s.state(), StageState::Stopped(reason));
            assert!(s.completed_trial().is_none());
        }
    }
    // A detection-only tap with no common sample axis cannot prove quiet.
    assert_eq!(Unsynchronised.measured_leak(), None);
}

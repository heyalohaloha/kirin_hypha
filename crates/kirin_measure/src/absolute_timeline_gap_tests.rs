use super::*;
#[test]
fn nonfinite_and_missing_aperture_restart_the_four_aperture_gate() {
    for fs in [44100, 48000, 88200, 96000, 176400, 192000] {
        let n = fs as usize / 10;
        let tone = (0..n)
            .flat_map(|i| {
                [0.25 * (std::f64::consts::TAU * 997. * i as f64 / fs as f64).sin() as f32; 2]
            })
            .collect::<Vec<_>>();
        for bad_aperture in [true, false] {
            let mut analyzer = AbsoluteContinuousAnalyzer::new(fs, 2).unwrap();
            analyzer.reset_at_epoch(0).unwrap();
            for j in 1..=5 {
                analyzer.analyze_aperture(&tone, (j * n) as i64, 1).unwrap();
            }
            if bad_aperture {
                let mut bad = tone.clone();
                bad[13] = f32::NAN;
                assert!(analyzer.analyze_aperture(&bad, (6 * n) as i64, 1).is_err());
            }
            let mut seen = false;
            for j in 1..=6 {
                for frame in analyzer
                    .analyze_aperture(&tone, ((6 + j) * n) as i64, 1)
                    .unwrap()
                {
                    let fresh = frame.presentation_end_samples - (6 * n) as i64;
                    if fresh < 4 * n as i64 {
                        assert!(frame.lufs_m.is_none() && frame.true_peak.is_none());
                    } else {
                        seen |= frame.lufs_m.is_some() && frame.true_peak.is_some();
                    }
                }
            }
            assert!(seen);
        }
    }
}

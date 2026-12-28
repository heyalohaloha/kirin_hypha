// Actual spectrum analyzers + raw/shape comparison with independent integer
// delay and known physical gain. Native exchange qualification separate.
use kirin_measure::spectrum::{difference_post_minus_pre, SpectrumAnalyzer, SpectrumScope};
#[test]
fn n1752_spectrum_delta() {
    for rate in [44100_u32, 48000, 96000, 192000] {
        for scope in [SpectrumScope::Full, SpectrumScope::Low] {
            let mut meter = SpectrumAnalyzer::new_for_scope(rate, scope).unwrap();
            let n = meter.aperture_samples();
            let x = (0..n)
                .map(|i| {
                    let t = i as f64 / f64::from(rate);
                    (0.13 * (std::f64::consts::TAU * 997. * t).sin()
                        + 0.08 * (std::f64::consts::TAU * 71. * t).sin()) as f32
                })
                .collect::<Vec<_>>();
            for delay in [0_usize, 1, 63, 4096, 48000] {
                let gain = 10_f32.powf(-3.7 / 20.);
                let mut physical = vec![0.; delay];
                physical.extend(x.iter().map(|v| v * gain));
                let endpoint = n as i64;
                let a = meter.analyze(&x, None, endpoint, 1).unwrap();
                let b = meter
                    .analyze(&physical[delay..delay + n], None, endpoint, 2)
                    .unwrap();
                let delta = difference_post_minus_pre(&b, &a).expect("same content aperture");
                let mut seen = 0;
                for i in 0..delta.raw_db.len() {
                    if a.dbfs[i] < -75. || b.dbfs[i] < -75. {
                        continue;
                    }
                    seen += 1;
                    let raw = delta.raw_db[i];
                    println!(
                        "FREQ_RAW\t{rate}\t{scope:?}\t{delay}\t{i}\t{raw}\t{:?}",
                        delta.shape_valid[i]
                    );
                    assert!((raw + 3.7).abs() <= 0.1);
                    if delta.shape_valid[i] {
                        assert!(delta.shape_db[i].abs() <= 0.1);
                    }
                }
                assert!(seen > 0);
                assert!(delta
                    .energy_delta_db
                    .is_some_and(|v| (v + 3.7).abs() <= 0.1));
                // Incorrect content endpoint cannot borrow PRE.
                let wrong = meter
                    .analyze(&physical[delay..delay + n], None, endpoint + 1, 2)
                    .unwrap();
                assert!(difference_post_minus_pre(&wrong, &a).is_none());
                let alternate = if rate == 48000 { 96000 } else { 48000 };
                let mut alternate = SpectrumAnalyzer::new_for_scope(alternate, scope).unwrap();
                let other = vec![0.1; alternate.aperture_samples()];
                let other = alternate.analyze(&other, None, endpoint, 2).unwrap();
                assert!(difference_post_minus_pre(&other, &a).is_none());
            }
        }
    }
}

use kirin_measure::measure_offline::{
    harmonic_steady::last_window,
    harmonics::{analyze_captured_tone, Level},
};
#[test]
fn last_local_fit_removes_earlier_harmonic_from_returned_value() {
    for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
        let n =
            kirin_measure::measure_offline::harmonic_temporal::harmonic_capture_frames(fs as u32)
                as usize;
        let bin = (1000_f64 * n as f64 / fs).round() as usize;
        let hz = bin as f64 * fs / n as f64;
        let pre: Vec<_> = (0..n)
            .map(|i| 0.2 * (std::f64::consts::TAU * hz * i as f64 / fs).sin())
            .collect();
        let post: Vec<_> = pre
            .iter()
            .enumerate()
            .map(|(i, x)| {
                x + (if i < n / 4 { 0.02 } else { 0.002 })
                    * (std::f64::consts::TAU * 2. * hz * i as f64 / fs).sin()
            })
            .collect();
        let old = analyze_captured_tone(&pre, &post, None, fs, bin).unwrap();
        let result = last_window(&pre, &post, None, fs, &old, None);
        let a = result.unwrap();
        let (Level::ObservedDb(thd), Level::ObservedDb(thdn)) = (a.thd_db, a.thdn_db) else {
            panic!("unqualified {fs}")
        };
        assert!((thd + 40.).abs() < 0.05, "THD {thd} at {fs}");
        assert!(
            (thdn - 10. * (0.0001_f64 / (1. + 0.0001)).log10()).abs() < 0.05,
            "THD+N {thdn} at {fs}"
        );
        assert!(matches!(a.harmonics[0].post_dbc, Level::ObservedDb(x) if (x+40.).abs()<0.05));
    }
}

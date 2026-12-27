use kirin_measure::{channel_layout::ChannelLayout, stereo_meter::StereoMeter};
#[test]
fn latch_only_for_fullscale_sample_and_clear_preserves_session_count() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        for ch in 0..2 {
            for magnitude in [0.999_f64, 1.0, 1.001] {
                let mut m = StereoMeter::new(rate, ChannelLayout::stereo()).unwrap();
                let mut x = vec![0.; rate as usize / 10 * 2];
                x[ch] = magnitude;
                assert!(m.push_observation(&x));
                let snap = m.snapshot();
                assert_eq!(snap.clip_latched[ch], magnitude >= 1.);
                assert!(!snap.clip_latched[1 - ch]);
                let before = m.session_clip_events();
                assert_eq!(before[ch], u64::from(magnitude >= 1.));
                m.clear_peak_clip_holds();
                assert!(!m.snapshot().clip_latched[ch]);
                assert_eq!(m.session_clip_events(), before);
                assert!(m.push_observation(&vec![0.; rate as usize / 10 * 2]));
                assert!(!m.snapshot().clip_latched[ch]);
                println!("CLIP\t{rate}\t{ch}\t{magnitude}\tPASS");
            }
        }
    }
}

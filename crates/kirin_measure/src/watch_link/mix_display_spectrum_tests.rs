use super::*;

#[test]
fn watch_mix_display_spectrum_does_not_export_partial_or_nonfinite_pairs() {
    use crate::channel_layout::ChannelLayout;
    use crate::SpectrumRuntime;
    use std::time::Instant;
    let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    assert!(runtime.set_mid_side_enabled(true));
    let now = Instant::now();
    runtime.seed_watch_spectrum_for_test(now);
    let (_, _, frames) = runtime.try_watch_spectrum(now, true).unwrap();
    let mut frames = frames.unwrap();
    assert!(Spectrum::from_frames(&frames).is_some());
    frames.side.as_mut().unwrap().scope = SpectrumScope::Low;
    assert!(Spectrum::from_frames(&frames).is_none());
    let (_, _, frames) = runtime.try_watch_spectrum(now, true).unwrap();
    let mut frames = frames.unwrap();
    frames.primary.dbfs[0] = f32::NAN;
    assert!(Spectrum::from_frames(&frames).is_none());
    frames.primary.dbfs[0] = f32::INFINITY;
    assert!(Spectrum::from_frames(&frames).is_none());
}

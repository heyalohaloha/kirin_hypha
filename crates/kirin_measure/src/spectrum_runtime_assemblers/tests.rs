use super::*;

#[test]
fn mid_side_continuity_survives_skipped_polls_but_not_aperture_resets() {
    fn aperture(assembler: &mut SpectrumAssembler, start: i64) -> MidSideSpectrumFrame {
        assert!(assembler.begin_block(start, 11));
        (0..4_800)
            .filter_map(|_| assembler.push_mid_side_frame(0.25, Some(0.125)))
            .last()
            .unwrap()
    }
    let mut assembler = SpectrumAssembler::new(SpectrumAnalyzer::new(48_000).unwrap(), 2);
    let first = aperture(&mut assembler, 0);
    let _skipped = aperture(&mut assembler, 4_800);
    let latest = aperture(&mut assembler, 9_600);
    assert_ne!(first.continuity, 0);
    assert_eq!(first.continuity, latest.continuity);
    assert_eq!(
        latest.presentation_end_samples() - first.presentation_end_samples(),
        9_600
    );
    let gap = aperture(&mut assembler, 19_200);
    assert_ne!(gap.continuity, latest.continuity);
    let seek = aperture(&mut assembler, 0);
    assert_ne!(seek.continuity, gap.continuity);
    assert!(assembler.push_mid_side_frame(f32::NAN, Some(0.0)).is_none());
    let resumed = aperture(&mut assembler, 4_800);
    assert_ne!(resumed.continuity, seek.continuity);
    assembler.reset();
    assert_ne!(
        aperture(&mut assembler, 9_600).continuity,
        resumed.continuity
    );
}

#[test]
fn analyzer_error_clears_state_and_requires_a_new_epoch() {
    let mut assembler = PerceptualAssembler::new(48_000, 2).unwrap();
    assert!(assembler.begin_block(0, 1, Some(0)));
    for _ in 0..4_800 {
        let _ = assembler.push_frame(0.1, Some(0.1), SpectrumChannelMode::Lr);
    }
    assert!(assembler.begin_block(4_800, 1, Some(0)));
    for _ in 0..4_800 {
        assert!(assembler
            .push_frame(0.1, Some(0.1), SpectrumChannelMode::Mid)
            .is_none());
    }
    assert!(assembler.take_rearm_required());
}

#[test]
fn mid_side_uses_one_window_and_matches_the_single_channel_definitions() {
    let mut assembler = SpectrumAssembler::new(SpectrumAnalyzer::new(48_000).unwrap(), 2);
    assert!(assembler.begin_block(0, 11));
    let mut output = None;
    let mut left = Vec::with_capacity(4_800);
    let mut right = Vec::with_capacity(4_800);
    for index in 0..4_800 {
        let phase = index as f32 * 0.021;
        let l = phase.sin() * 0.5;
        let r = (phase * 1.7).cos() * 0.25;
        left.push(l);
        right.push(r);
        output = assembler.push_mid_side_frame(l, Some(r)).or(output);
    }
    let output = output.expect("one cadence-aligned Mid/Side frame");
    let left = &left[704..];
    let right = &right[704..];
    let mut expected = SpectrumAnalyzer::new(48_000).unwrap();
    let mid = expected
        .analyze_mode(left, Some(right), SpectrumChannelMode::Mid, 4_800, 11)
        .unwrap();
    let side = expected
        .analyze_mode(left, Some(right), SpectrumChannelMode::Side, 4_800, 11)
        .unwrap();
    assert_eq!(
        output.mid.dbfs.map(f32::to_bits),
        mid.dbfs.map(f32::to_bits)
    );
    assert_eq!(
        output.side.dbfs.map(f32::to_bits),
        side.dbfs.map(f32::to_bits)
    );
    assert_eq!(output.presentation_end_samples(), 4_800);
}

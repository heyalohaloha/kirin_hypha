use super::*;

#[test]
fn w5_reaper_linear_seals_reject_shifted_pcm_without_publishing_samples() {
    let channels = 2;
    let frames = 4800;
    let count = 6 * frames * channels;
    let mut state = 0xf00d_a111_u32;
    let pre: Vec<f64> = (0..count + channels)
        .map(|i| {
            state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            if i < 128 {
                0.0
            } else {
                f64::from((state >> 10) as f32 / 4_194_304.0 - 0.5)
            }
        })
        .collect();
    let sealed = |input: &[f64]| {
        let mut tracker = CellSeals::default();
        for cell in input.chunks_exact(frames * channels) {
            tracker.push(cell, channels);
        }
        tracker.seal(4).unwrap()
    };
    let expected = sealed(&pre[channels..]);
    for gain in [1.0, 0.5] {
        let correct: Vec<_> = pre[channels..].iter().map(|x| x * gain).collect();
        let delayed: Vec<_> = pre[..count].iter().map(|x| x * gain).collect();
        assert!(!expected.contradicts(sealed(&correct)));
        assert!(expected.contradicts(sealed(&delayed)));
    }
    let varying: Vec<_> = pre[..count]
        .iter()
        .enumerate()
        .map(|(i, x)| {
            x * if (i / (frames * channels)).is_multiple_of(2) {
                0.5
            } else {
                1.0
            }
        })
        .collect();
    assert!(
        !expected.contradicts(sealed(&varying)),
        "one independent gain per cell is not agreement"
    );
    let limiter: Vec<_> = pre[channels..]
        .iter()
        .map(|x| x.clamp(-0.1_f32 as f64, 0.1_f32 as f64))
        .collect();
    assert!(
        !expected.contradicts(sealed(&limiter)),
        "altered shape does not disprove the host"
    );
    let constant = sealed(&vec![0.125; count]);
    assert!(
        !constant.contradicts(constant),
        "periodic equality cannot choose a wrong offset"
    );
}

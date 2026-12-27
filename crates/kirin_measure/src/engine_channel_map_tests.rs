//! The channel map, proved through the shipping constructor.
//!
//! `MeasureEngine::new` is the only way the product builds a loudness meter, so these tests go
//! through it rather than through a hand-built `EbuR128`. Removing the `set_channel_map` call
//! inside it must make one of them fail (試験規律 §9.2 ⑤).
//!
//! **実測（B-973）: `set_channel_map` を無効化したとき、1,524 件のうち落ちるのは 1 件だけである。**
//! `seven_one_four_proves_the_map_is_applied_because_five_one_cannot` がその 1 件で、ほかは
//! 同じ 7.1.4 の重み付け試験（`the_surround_pair_carries_...`）を含めてすべて通る。
//! ebur128 の 6ch 既定 map が正しい 5.1 map と一致し、Ls / Rs の 1.41 も index 4 / 5 で
//! 既定どおり付くためである。**この 1 件が map 適用そのものを支える唯一の検出器である。**
//! 5.1 の出荷対応と、map 機構の検証は別物として扱う（D-1 は出荷順の決定であって検証手段の決定ではない）。
//!
//! Expected values come from ITU-R BS.1770-4 §2 Table 3 (Gi = 1.0 for the front channels, 1.41 for
//! left/right surround), not from this crate's own tables.

use super::*;
use crate::channel_layout::{ChannelLayout, LayoutId};

const SR: u32 = 48_000;
/// Long enough for Integrated to gate open; also several momentary windows.
const SECONDS: usize = 4;

/// A −20 dBFS 997 Hz sine placed in exactly one channel of an otherwise silent buffer.
fn tone_in_one_channel(channels: usize, channel: usize) -> Vec<f64> {
    let frames = SR as usize * SECONDS;
    let mut out = vec![0.0; frames * channels];
    for frame in 0..frames {
        let phase = std::f64::consts::TAU * 997.0 * frame as f64 / SR as f64;
        out[frame * channels + channel] = 0.1 * phase.sin();
    }
    out
}

/// Integrated loudness of that signal, through the shipping engine.
fn integrated_for_channel(layout: ChannelLayout, channel: usize) -> Option<f64> {
    let channels = layout.channel_count();
    let mut engine = MeasureEngine::new(SR, layout).expect("engine");
    let samples = tone_in_one_channel(channels, channel);
    for chunk in samples.chunks(SR as usize / 10 * channels) {
        let _ = engine.push(chunk);
    }
    engine.finalize().lufs_i
}

/// **map 機構そのものの検出器。** 製品対応レイアウトの宣言ではない。
#[test]
fn seven_one_four_proves_the_map_is_applied_because_five_one_cannot() {
    // ebur128's default map fixes every channel past index 5 to `Unused`, so at 7.1.4 the four
    // ceiling channels and the two rear surrounds would contribute nothing. Top Front Left sits at
    // index 6. If the constructor stops applying the map, this is silence.
    let layout = ChannelLayout::by_id(LayoutId::Surround7_1_4);
    let tfl = layout
        .index_of(crate::channel_layout::ChannelRole::TopFrontLeft)
        .expect("7.1.4 has Top Front Left");
    assert_eq!(tfl, 6, "the buffer order this test depends on");

    let left = integrated_for_channel(layout, 0).expect("Left must produce loudness");
    let ceiling = integrated_for_channel(layout, tfl)
        .expect("a ceiling channel must produce loudness, not be dropped as Unused");

    // Up045 carries no BS.1770-4 surround weighting, so it is the same loudness as Left.
    assert!(
        (ceiling - left).abs() < 0.01,
        "Top Front Left {ceiling} LUFS should equal Left {left} LUFS"
    );
}

#[test]
fn the_surround_pair_carries_the_standard_weighting_and_the_front_does_not() {
    // BS.1770-4 Table 3: Gi = 1.41 for left/right surround, 1.0 for L/R/C. 10·log10(1.41) LU.
    let layout = ChannelLayout::by_id(LayoutId::Surround7_1_4);
    let lss = layout
        .index_of(crate::channel_layout::ChannelRole::LeftSurroundSide)
        .expect("7.1.4 has Left Surround Side");

    let left = integrated_for_channel(layout, 0).expect("Left");
    let side = integrated_for_channel(layout, lss).expect("Left Surround Side");

    let expected = 10.0 * 1.41_f64.log10();
    assert!(
        (side - left - expected).abs() < 0.02,
        "surround weighting should be {expected:.4} LU, measured {:.4}",
        side - left
    );
}

#[test]
fn lfe_is_not_counted_as_loudness() {
    // BS.1770-4 §2: the LFE channel is excluded. An LFE-only programme has no loudness at all.
    let layout = ChannelLayout::by_id(LayoutId::Surround5_1);
    let lfe = layout
        .index_of(crate::channel_layout::ChannelRole::Lfe)
        .expect("5.1 has LFE");
    assert_eq!(
        integrated_for_channel(layout, lfe),
        None,
        "an LFE-only signal must not register as loudness"
    );
}

#[test]
fn mono_and_stereo_keep_the_loudness_the_default_map_gave_them() {
    // The explicit map must not move the values the shipping mono/stereo path already produces.
    // Both Centre (mono) and Left/Right weigh 1.0, so a tone at the same level reads the same.
    let mono = integrated_for_channel(ChannelLayout::mono(), 0).expect("mono");
    let stereo_left = integrated_for_channel(ChannelLayout::stereo(), 0).expect("stereo left");
    assert!(
        (mono - stereo_left).abs() < 0.01,
        "mono {mono} LUFS and one stereo channel {stereo_left} LUFS must agree"
    );
}

#[test]
fn n1762_mono_one_side_and_two_sides_have_the_independent_sum() {
    for rate in [44100u32, 48000, 88200, 96000, 176400, 192000] {
        let mut results = Vec::new();
        for mode in 0..4 {
            let layout = if mode == 0 {
                ChannelLayout::mono()
            } else {
                ChannelLayout::stereo()
            };
            let channels = layout.channel_count();
            let mut engine = MeasureEngine::new(rate, layout).unwrap();
            let mut frame = 0usize;
            while frame < rate as usize * 4 {
                let end = (frame + 4096).min(rate as usize * 4);
                let samples: Vec<f64> = (frame..end)
                    .flat_map(|i| {
                        let tone =
                            0.1 * (std::f64::consts::TAU * 997.0 * i as f64 / rate as f64).sin();
                        (0..channels).map(move |ch| match mode {
                            0 | 3 => tone,
                            1 if ch == 0 => tone,
                            2 if ch == 1 => tone,
                            _ => 0.,
                        })
                    })
                    .collect();
                engine.push(&samples);
                frame = end;
            }
            results.push(engine.finalize());
        }
        let mono = results[0].lufs_i.unwrap();
        for row in &results[1..3] {
            assert!((row.lufs_i.unwrap() - mono).abs() < 0.01);
        }
        assert!((results[3].lufs_i.unwrap() - mono - 10.0_f64 * 2.0_f64.log10()).abs() < 0.02);
        let peak = results[0].max_true_peak.unwrap();
        for row in &results[1..] {
            assert!((row.max_true_peak.unwrap() - peak).abs() < 0.01);
        }
    }
}

#[test]
fn n1762_nonfinite_gap_then_ten_seconds_finite_recovery() {
    let mut failures = 0;
    for rate in [44100u32, 48000, 88200, 96000, 176400, 192000] {
        for channels in [1usize, 2] {
            let layout = if channels == 1 {
                ChannelLayout::mono()
            } else {
                ChannelLayout::stereo()
            };
            let finite: Vec<f64> = (0..rate as usize * 10)
                .flat_map(|i| {
                    let v = 0.1 * (std::f64::consts::TAU * 997.0 * i as f64 / rate as f64).sin();
                    (0..channels).map(move |_| v)
                })
                .collect();
            let mut base = MeasureEngine::new(rate, layout).unwrap();
            for chunk in finite.chunks(4096 * channels) {
                base.push(chunk);
            }
            let expected = base.finalize();
            for bad in [
                f64::NAN,
                f64::INFINITY,
                f64::NEG_INFINITY,
                10.0_f64.powf(24. / 20.),
                (1e39_f64 as f32) as f64,
            ] {
                for whole in [false, true] {
                    let mut engine = MeasureEngine::new(rate, layout).unwrap();
                    let mut block = vec![0.0; 64 * channels];
                    for i in 0..if whole { 64 } else { 1 } {
                        block[i * channels] = bad;
                    }
                    engine.push(&block);
                    for chunk in finite.chunks(4096 * channels) {
                        engine.push(chunk);
                    }
                    let recovered = engine.finalize();
                    let ok = if bad.is_finite() {
                        recovered.max_true_peak.is_some_and(|peak| peak >= 23.9)
                    } else {
                        recovered
                            .lufs_i
                            .zip(expected.lufs_i)
                            .is_some_and(|(a, b)| (a - b).abs() < 0.1)
                            && recovered
                                .max_true_peak
                                .zip(expected.max_true_peak)
                                .is_some_and(|(a, b)| (a - b).abs() < 0.1)
                    };
                    failures += usize::from(!ok);
                    println!("rate={rate} ch={channels} bad={bad} whole={whole} expected={expected:?} actual={recovered:?} pass={ok}");
                }
            }
        }
    }
    assert_eq!(failures, 0, "all 120 gap rows evaluated");
}

#[test]
fn n1762_gap_must_not_republish_partial_windows_or_erase_prior_max() {
    let rate = 48000u32;
    let mut engine = MeasureEngine::new(rate, ChannelLayout::mono()).unwrap();
    let tone: Vec<f64> = (0..rate as usize * 4)
        .map(|i| 0.5 * (std::f64::consts::TAU * 997. * i as f64 / rate as f64).sin())
        .collect();
    engine.push(&tone);
    let previous = engine.finalize().max_true_peak.unwrap();
    assert!(engine.push(&[f64::NAN]).is_none());
    let quieter: Vec<f64> = tone.iter().map(|x| x * 0.1).collect();
    for (i, slot) in quieter.chunks(rate as usize / 10).enumerate() {
        let result = engine.push(slot).unwrap();
        if i < 3 {
            assert!(
                result.lufs_m.is_none() && result.true_peak.is_none() && result.crest.is_none()
            );
        } else {
            assert!(result.lufs_m.is_some() && result.true_peak.is_some());
        }
        if i < 29 {
            assert!(result.lufs_s.is_none() && result.psr.is_none());
        } else {
            assert!(result.lufs_s.is_some() && result.psr.is_some());
        }
    }
    assert!((engine.finalize().max_true_peak.unwrap() - previous).abs() < 0.1);
}

#[test]
fn n1762_physical_trace_grid_after_one_missing_sample_never_shifts() {
    for rate in [44100u32, 48000, 88200, 96000, 176400, 192000] {
        let mut engine = MeasureEngine::new(rate, ChannelLayout::mono()).unwrap();
        let step = u64::from(rate / 10);
        let start = step * 10 + 1;
        engine.push(
            &(0..rate as usize)
                .map(|i| 0.1 * (std::f64::consts::TAU * 997.0 * i as f64 / rate as f64).sin())
                .collect::<Vec<_>>(),
        );
        engine.cut_meter_gap();
        engine.align_trace_after_nonfinite();
        let mut endpoints = Vec::new();
        let mut pos = start;
        let samples: Vec<_> = (0..rate as usize * 4)
            .map(|i| 0.1 * (std::f64::consts::TAU * 997.0 * i as f64 / rate as f64).sin())
            .collect();
        for chunk in samples.chunks(4096) {
            let before = engine.total_frames();
            let pending = engine.pending_frames();
            let clock = crate::MeterClockStart {
                position_samples: Some(pos as i64),
                epoch: Some(1),
                source: crate::CaptureClockSource::ProjectTimeline,
                ..Default::default()
            };
            engine.push_trace_observed_at(chunk, clock, |n, result, _| {
                let endpoint = pos + (n - before).saturating_sub(pending);
                endpoints.push((endpoint, result.lufs_m.is_some(), result.lufs_s.is_some()));
            });
            pos += chunk.len() as u64;
        }
        assert!(!endpoints.is_empty());
        assert!(endpoints.iter().all(|(end, _, _)| end % step == 0));
        assert_eq!(endpoints[0].0, step * 11);
        assert!(endpoints
            .iter()
            .filter(|(end, _, _)| end - start < step * 4)
            .all(|(_, m, _)| !*m));
        assert!(endpoints
            .iter()
            .filter(|(end, _, _)| end - start < step * 30)
            .all(|(_, _, s)| !*s));
        assert!(endpoints.iter().any(|(end, m, _)| *end == step * 15 && *m));
        assert!(endpoints.iter().any(|(end, _, s)| *end == step * 41 && *s));
    }
}

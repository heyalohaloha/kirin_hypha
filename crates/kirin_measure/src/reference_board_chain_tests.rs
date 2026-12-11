use super::*;
use crate::meter_session::MeterSession;
use crate::spectrum::{SpectrumAnalyzer, SpectrumChannelMode, SpectrumScope};
use crate::CaptureClockSource;

fn config(sample_rate: u32, channels: usize) -> BoardConfig {
    BoardConfig {
        sample_rate,
        layout: ChannelLayout::mono_or_stereo_by_count(channels).unwrap(),
        spectrum_scope: SpectrumScope::Full,
        spectrum_mode: SpectrumChannelMode::Lr,
    }
}

fn identity() -> BoardIdentity {
    BoardIdentity {
        clock: BoardClock {
            owner: 1,
            clock_id: 2,
            timeline_epoch: 3,
            kind: CaptureClockSource::ProjectTimeline,
        },
        generation: 4,
        role: ReferenceBoardRole::C,
        selection: 5,
        mapping: 6,
        gain_epoch: 7,
    }
}

fn interval(config: BoardConfig, sequence: u64, start: i64, frames: i64) -> BoardInterval {
    BoardInterval {
        identity: identity(),
        sequence,
        sample_rate: config.sample_rate,
        layout: config.layout,
        host: SampleRange {
            start,
            end: start + frames,
        },
        mapped_source: SampleRange {
            start: start + 377,
            end: start + frames + 377,
        },
    }
}

fn tone(frame: usize, rate: u32, frequency: f64) -> f32 {
    (0.15 * (std::f64::consts::TAU * frame as f64 * frequency / f64::from(rate)).sin()) as f32
}

fn feed(
    board: &mut ReferenceBoardChain,
    config: BoardConfig,
    pcm: &[f32],
    mut seq: u64,
    mut start: i64,
    mut a: Option<&mut MeterSession>,
) -> u64 {
    let channels = config.layout.channel_count();
    for block in pcm.chunks(MAX_BLOCK_FRAMES * channels) {
        let span = interval(config, seq, start, (block.len() / channels) as i64);
        assert_eq!(board.push(span, block), BoardPush::Accepted);
        if let Some(native) = a.as_deref_mut() {
            native.push_active_at(
                &block.iter().map(|v| f64::from(*v)).collect::<Vec<_>>(),
                MeterClockStart {
                    position_samples: Some(start),
                    epoch: Some(span.identity.clock.timeline_epoch),
                    source: span.identity.clock.kind,
                    ..MeterClockStart::unknown()
                },
            );
        }
        seq += 1;
        start = span.host.end;
    }
    seq
}

#[test]
fn board_matches_the_native_meter_and_fft_from_the_same_pcm() {
    let config = config(48_000, 2);
    let frames = 144_000;
    let pcm: Vec<_> = (0..frames)
        .flat_map(|i| {
            [
                tone(i, config.sample_rate, 1_000.0),
                tone(i, config.sample_rate, 1_000.0) * 0.5,
            ]
        })
        .collect();
    let mut board = ReferenceBoardChain::new(config).unwrap();
    let mut native = MeterSession::new(config.sample_rate, config.layout).unwrap();
    feed(&mut board, config, &pcm, 1, 0, Some(&mut native));
    let span = interval(config, 1, 0, frames as i64);
    assert!(board.read().unwrap().lufs_i.is_none());
    assert!(board.seal_cue(span.identity, span.host, span.mapped_source));
    let receipt = board.read().unwrap();
    assert_eq!(receipt.valid_bits(), 0xff);
    let native = native.snapshot();
    assert_eq!(
        receipt.vu.unwrap().value,
        [native.stereo.vu_dbfs[0], native.stereo.vu_dbfs[1]]
    );
    assert_eq!(receipt.lufs_s.map(|r| r.value), native.current.lufs_s);
    assert_eq!(receipt.psr.map(|r| r.value), native.current.psr);
    assert_eq!(receipt.crest.map(|r| r.value), native.current.crest);
    assert_eq!(receipt.true_peak.map(|r| r.value), native.current.true_peak);
    assert_eq!(receipt.lufs_i.map(|r| r.value), native.summary.lufs_i);
    let space = receipt.space.unwrap().value;
    assert_eq!(space.correlation, native.stereo.correlation);
    assert_eq!(space.balance_db, native.stereo.balance_db);
    assert_eq!(space.balance_state, native.stereo.balance_state);
    assert_eq!(space.density, Some(native.stereo.field_density));
    assert_eq!(space.mono_sum.unwrap().value, native.stereo.mono_sum_db);
    let spectrum = receipt.frequency.unwrap();
    let n = &pcm[spectrum.window.host.start as usize * 2..spectrum.window.host.end as usize * 2];
    let left: Vec<_> = n.iter().step_by(2).copied().collect();
    let right: Vec<_> = n.iter().skip(1).step_by(2).copied().collect();
    let mut analyzer =
        SpectrumAnalyzer::new_for_scope(config.sample_rate, config.spectrum_scope).unwrap();
    let fft = analyzer
        .analyze_mode(
            &left,
            Some(&right),
            config.spectrum_mode,
            spectrum.window.host.end,
            span.identity.generation,
        )
        .unwrap();
    assert_eq!(spectrum.value, fft);
    assert_eq!(
        spectrum.window.mapped_source.start,
        spectrum.window.host.start + 377
    );
}

#[test]
fn partial_first_cell_and_mono_do_not_certify_full_stereo_or_early_short_term() {
    let config = config(44_105, 1);
    let mut board = ReferenceBoardChain::new(config).unwrap();
    let step = 4_411_i64;
    let start = 9;
    let end = 30 * step;
    let pcm: Vec<_> = (0..(end - start) as usize)
        .map(|i| tone(i, config.sample_rate, 997.0))
        .collect();
    let seq = feed(&mut board, config, &pcm, 1, start, None);
    let receipt = board.read().unwrap();
    assert_eq!(receipt.warmup.exact_100ms_cells, 29);
    assert!(receipt.lufs_s.is_none() && receipt.psr.is_none() && receipt.space.is_none());
    assert!(receipt.vu.unwrap().value[1].is_none());
    let tail: Vec<_> = (0..step as usize)
        .map(|i| tone(pcm.len() + i, config.sample_rate, 997.0))
        .collect();
    feed(&mut board, config, &tail, seq, end, None);
    let receipt = board.read().unwrap();
    let s = receipt.lufs_s.unwrap();
    assert_eq!(
        s.window.host,
        SampleRange {
            start: step,
            end: 31 * step
        }
    );
    assert!(receipt.space.is_none());
    let mut a = AWindowProof {
        clock: identity().clock,
        host: s.window.host,
        sample_rate: config.sample_rate,
        layout: config.layout,
        metric: BoardMetric::LufsS,
        filter_origin_host: start,
        ready: true,
    };
    assert!(s.window.matches_a(&a));
    a.host.end -= 1;
    assert!(!s.window.matches_a(&a));
    a.host.end += 1;
    a.clock.timeline_epoch += 1;
    assert!(!s.window.matches_a(&a));
}

#[test]
fn a_drop_gain_change_and_malformed_new_input_retire_old_facts() {
    let config = config(48_000, 1);
    let mut board = ReferenceBoardChain::new(config).unwrap();
    let pcm: Vec<_> = (0..19_200)
        .map(|i| tone(i, config.sample_rate, 997.0))
        .collect();
    let seq = feed(&mut board, config, &pcm, 1, 0, None);
    assert!(board.read().unwrap().true_peak.is_some());
    let next = interval(config, seq + 1, 19_201, 16);
    assert_eq!(board.push(next, &pcm[..16]), BoardPush::Restarted);
    assert_eq!(board.read().unwrap().valid_bits(), 0);
    let mut gain = interval(config, seq + 2, 19_217, 16);
    gain.identity.gain_epoch += 1;
    assert_eq!(board.push(gain, &pcm[..16]), BoardPush::Restarted);
    assert_eq!(board.push(next, &pcm[..16]), BoardPush::Stale);
    assert_eq!(
        board.read().unwrap().identity.gain_epoch,
        gain.identity.gain_epoch
    );
    let mut malformed = interval(config, seq + 3, 19_233, 16);
    malformed.identity.gain_epoch = gain.identity.gain_epoch;
    assert_eq!(board.push(malformed, &[f32::NAN; 16]), BoardPush::Invalid);
    assert!(board.read().is_none());
    assert_eq!(board.push(gain, &pcm[..16]), BoardPush::Stale);
}

#[test]
fn only_complete_exact_cues_can_seal_and_silence_has_no_loudness() {
    let config = config(48_000, 2);
    let mut board = ReferenceBoardChain::new(config).unwrap();
    feed(&mut board, config, &vec![0.0; 144_000 * 2], 1, 0, None);
    let mut short = interval(config, 1, 0, 143_999);
    assert!(!board.seal_cue(short.identity, short.host, short.mapped_source));
    short.host.end += 1;
    short.mapped_source.end += 1;
    assert!(board.seal_cue(short.identity, short.host, short.mapped_source));
    let receipt = board.read().unwrap();
    assert!(receipt.warmup.cue_sealed_at_exact_end);
    assert_eq!(receipt.valid_bits(), 0);
    let unprocessed_end = interval(config, 1, 0, 144_001);
    let mut board = ReferenceBoardChain::new(config).unwrap();
    feed(&mut board, config, &vec![0.0; 144_001 * 2], 1, 0, None);
    assert!(!board.seal_cue(
        unprocessed_end.identity,
        unprocessed_end.host,
        unprocessed_end.mapped_source
    ));
}

#[test]
fn integrated_uses_the_native_rectangular_gate_without_padding() {
    let config = config(48_000, 1);
    for (frames, gain, expect_integrated) in [
        (19_199, 1.0_f32, false),
        (19_200, 1.0_f32, true),
        (19_200, 1.0e-5_f32, false),
    ] {
        let pcm: Vec<_> = (0..frames)
            .map(|i| tone(i, config.sample_rate, 1_000.0) * gain)
            .collect();
        let span = interval(config, 1, 0, frames as i64);
        let mut board = ReferenceBoardChain::new(config).unwrap();
        let mut native = MeterSession::new(config.sample_rate, config.layout).unwrap();
        feed(&mut board, config, &pcm, 1, 0, Some(&mut native));
        let sealed = board.seal_cue(span.identity, span.host, span.mapped_source);
        let value = board.read().unwrap().lufs_i.map(|r| r.value);
        assert_eq!(value.is_some(), expect_integrated);
        if sealed {
            assert_eq!(value, native.snapshot().summary.lufs_i);
        }
    }
}

#[test]
fn a_rate_mismatch_and_failed_reconfiguration_cannot_reuse_a_receipt() {
    let old = config(48_000, 1);
    let mut board = ReferenceBoardChain::new(old).unwrap();
    let pcm = [0.1; 256];
    let first = interval(old, 1, 0, 256);
    assert_eq!(board.push(first, &pcm), BoardPush::Accepted);
    let new = config(44_100, 1);
    let second = interval(new, 2, 256, 256);
    assert_eq!(board.push(second, &pcm), BoardPush::Invalid);
    assert!(board.read().is_none());
    board.reconfigure(new).unwrap();
    assert_eq!(board.push(second, &pcm), BoardPush::Stale);
    let third = interval(new, 3, 256, 256);
    assert_eq!(board.push(third, &pcm), BoardPush::Accepted);
    assert!(board.reconfigure(config(1, 1)).is_err());
    assert!(board.read().is_none());
}

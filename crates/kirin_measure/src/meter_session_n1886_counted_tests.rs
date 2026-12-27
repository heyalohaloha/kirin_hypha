use super::*;
use crate::{CaptureClockSource, MeterClockStart};

fn clock(at: i64, epoch: u64) -> MeterClockStart {
    MeterClockStart {
        position_samples: Some(at),
        epoch: Some(epoch),
        source: CaptureClockSource::ProjectTimeline,
        ..Default::default()
    }
}
fn sine(rate: u32, channels: usize, frames: usize, amplitude: f64) -> Vec<f64> {
    (0..frames)
        .flat_map(|n| {
            let v = amplitude * (std::f64::consts::TAU * 1000. * n as f64 / f64::from(rate)).sin();
            std::iter::repeat_n(v, channels)
        })
        .collect()
}

#[test]
fn positioned_replay_keeps_absolute_windows_but_not_position_proof() {
    for (rate, channels, expected_i) in [
        (44100, 1, -19.729401427),
        (44100, 2, -16.719101470),
        (48000, 1, -19.729990922),
        (48000, 2, -16.719690966),
        (88200, 1, -19.732231935),
        (88200, 2, -16.721931979),
        (96000, 1, -19.732378663),
        (96000, 2, -16.722078707),
        (176400, 1, -19.732937564),
        (176400, 2, -16.722637608),
        (192000, 1, -19.732974222),
        (192000, 2, -16.722674265),
    ] {
        let layout = if channels == 1 {
            ChannelLayout::mono()
        } else {
            ChannelLayout::stereo()
        };
        let mut s = MeterSession::new(rate, layout).unwrap();
        let frames = (rate * 4) as usize;
        let a = sine(rate, channels, frames, 0.2);
        let b = sine(rate, channels, frames, 0.05);
        assert!(s.push_active_at(&a, clock(0, 1)));
        let first = s.snapshot();
        assert_eq!(first.active_frames, frames as u64);
        assert!(s.push_active_at(
            &b[..(rate as usize / 10) * channels],
            clock((rate * 40) as i64, 2)
        ));
        assert!(
            s.snapshot().current.psr.is_some(),
            "position jump alone does not cut audible PSR"
        );
        assert!(s.snapshot().continuous_observed_frames < 3 * u64::from(rate));
        assert!(s.push_active_at(
            &b[(rate as usize / 10) * channels..],
            clock((rate * 40 + rate / 10) as i64, 2)
        ));
        s.pause();
        let second = s.snapshot();
        assert_eq!(second.active_frames, 2 * frames as u64);
        assert!(
            (second.summary.lufs_i.unwrap() - expected_i).abs() <= 0.1,
            "rate={rate}, channels={channels}, measured={:?}, independent={expected_i}",
            second.summary.lufs_i
        );
        assert!(second.maximum.true_peak.unwrap() >= first.maximum.true_peak.unwrap());
        s.pause();
        assert_eq!(s.snapshot().active_frames, second.active_frames);
        // A real later occurrence at the same start is valid audio, not a duplicate receipt.
        assert!(s.push_active_at(&a, clock(0, 3)));
        assert_eq!(s.snapshot().active_frames, 3 * frames as u64);
        s.reset();
        let reset = s.snapshot();
        assert_eq!(reset.active_frames, 0);
        assert!(reset.summary.lufs_i.is_none() && reset.song_psr.is_none());
    }
}

// Formal 07:37 contract: three genuine playback occurrences equal the one-file
// concatenation, not three separate files. Low-level material remains active.
// 期待値は、製品と同じ率ごとの K の重み（vendor ebur128 の式）で別に計算した 400 ms の窓と gate。
// 48 kHz 以外は RLB の利得を 48 kHz にそろえる（BS.1770 は同じ周波数特性を求める）。そろえる前の式は
// 192 kHz で 0.032 LU 低かったので、48 kHz 以外の値はそろえた後の式で計算し直した。
#[test]
fn three_real_loops_match_the_counted_file_including_below_loudness_gate() {
    for (rate, channels, with_gate, expected_i) in [
        (44100, 1, false, -19.731068191),
        (44100, 1, true, -17.250587160),
        (44100, 2, false, -16.720768235),
        (44100, 2, true, -14.240287203),
        (48000, 1, false, -19.730003613),
        (48000, 1, true, -17.249522620),
        (48000, 2, false, -16.719703656),
        (48000, 2, true, -14.239222663),
        (88200, 1, false, -19.725948233),
        (88200, 1, true, -17.245467322),
        (88200, 2, false, -16.715648276),
        (88200, 2, true, -14.235167365),
        (96000, 1, false, -19.725682281),
        (96000, 1, true, -17.245201367),
        (96000, 2, false, -16.715382324),
        (96000, 2, true, -14.234901411),
        (176400, 1, false, -19.724668912),
        (176400, 1, true, -17.244187957),
        (176400, 2, false, -16.714368956),
        (176400, 2, true, -14.233888001),
        (192000, 1, false, -19.724602442),
        (192000, 1, true, -17.244121480),
        (192000, 2, false, -16.714302485),
        (192000, 2, true, -14.233821524),
    ] {
        let layout = if channels == 1 {
            ChannelLayout::mono()
        } else {
            ChannelLayout::stereo()
        };
        let mut s = MeterSession::new(rate, layout).unwrap();
        let frames = (rate * 4) as usize;
        let mut a = sine(rate, channels, frames, 0.2);
        a.extend(sine(
            rate,
            channels,
            frames,
            if with_gate { 0.00001 } else { 0.05 },
        ));
        for take in 1..=3 {
            assert!(s.push_active_at(&a, clock(0, take)));
        }
        s.pause();
        let end = s.snapshot();
        assert_eq!(end.active_frames, 24 * u64::from(rate));
        let i = end.summary.lufs_i.unwrap();
        assert!(
            (i - expected_i).abs() <= 0.01,
            "rate={rate} channels={channels} gate={with_gate} native={i} independent={expected_i}"
        );
    }
}

// Same PCM, one meter, two different project position histories. Long runs
// stream the periodic source; no 200-loop allocation. Position history proof
// is checked separately. The user-facing PSR must not disappear at a wrap.
#[test]
fn position_only_loops_do_not_restart_absolute_windows() {
    for rate in [44100u32, 48000, 88200, 96000, 176400, 192000] {
        for seconds in [1.5f64, 1.23, 1.234567, 3.0001] {
            let frames = (seconds * f64::from(rate)).round() as usize;
            let a = sine(rate, 1, frames, 0.2);
            for count in [1u64, 8, 200] {
                let mut heard = MeterSession::new(rate, ChannelLayout::mono()).unwrap();
                let mut file = MeterSession::new(rate, ChannelLayout::mono()).unwrap();
                for take in 0..count {
                    for (i, x) in a.chunks((rate / 10) as usize).enumerate() {
                        let at = (i as u64 * u64::from(rate / 10)) as i64;
                        assert!(heard.push_active_at(x, clock(at, take + 1)));
                        assert!(file.push_active(x));
                        let h = heard.snapshot();
                        if h.observed_frames >= u64::from(rate) * 3 {
                            assert!(
                                h.current.lufs_s.is_some() && h.current.psr.is_some(),
                                "rate={rate} length={seconds} pass={take} endpoint={}",
                                h.observed_frames
                            );
                        }
                    }
                }
                heard.pause();
                file.pause();
                let a = heard.snapshot();
                let b = file.snapshot();
                assert_eq!(a.active_frames, b.active_frames);
                for (x, y) in [
                    (a.summary.lufs_i, b.summary.lufs_i),
                    (a.summary.lra, b.summary.lra),
                    (a.summary.max_true_peak, b.summary.max_true_peak),
                ] {
                    match (x, y) {
                        (Some(x), Some(y)) => {
                            assert!((x - y).abs() <= 0.01, "{rate} {seconds} {count} {x} {y}")
                        }
                        (None, None) => (),
                        _ => panic!("missing asymmetry"),
                    }
                }
                // M/S/PSR current frames can have different project-grid
                // endpoints. Never compare unlike endpoints as a measured delta.
                if a.observed_frames == b.observed_frames {
                    for (x, y) in [
                        (a.current.lufs_m, b.current.lufs_m),
                        (a.current.lufs_s, b.current.lufs_s),
                        (a.current.crest, b.current.crest),
                        (a.current.true_peak, b.current.true_peak),
                        (a.current.psr, b.current.psr),
                    ] {
                        if let (Some(x), Some(y)) = (x, y) {
                            assert!((x - y).abs() <= 0.01, "{rate} {seconds} {count} {x} {y}");
                        }
                    }
                }
            }
        }
    }
}

// No second product filter. This independent test compares the same vendor
// filter state fed in old 10ms chunks and new rational 1ms cells.
#[test]
fn one_ms_vendor_feeding_keeps_every_ebu_fact_bit_identical() {
    use ebur128::{EbuR128, Mode};
    fn same(a: Result<f64, ebur128::Error>, b: Result<f64, ebur128::Error>) {
        match (a, b) {
            (Ok(x), Ok(y)) => assert_eq!(x.to_bits(), y.to_bits()),
            (Err(_), Err(_)) => (),
            _ => panic!("query availability changed"),
        }
    }
    // Every value of every rate is compared first. The cost is judged after the last one, so
    // a slow machine cannot stop the comparison of the values that remain.
    let mut costs = Vec::new();
    for rate in [44100u32, 48000, 88200, 96000, 176400, 192000] {
        for channels in [1u32, 2] {
            let mode = Mode::I | Mode::LRA | Mode::M | Mode::S | Mode::TRUE_PEAK;
            let mut old = EbuR128::new(channels, rate, mode).unwrap();
            let mut new = EbuR128::new(channels, rate, mode).unwrap();
            let layout = if channels == 1 {
                ChannelLayout::mono()
            } else {
                ChannelLayout::stereo()
            };
            old.set_channel_map(&layout.loudness_map()).unwrap();
            new.set_channel_map(&layout.loudness_map()).unwrap();
            old.enable_cached_summary_queries().unwrap();
            new.enable_cached_summary_queries().unwrap();
            old.enable_cached_window_queries();
            new.enable_cached_window_queries();
            let mut seed = 18860747u64;
            let mut old_blocks = Vec::with_capacity(3000);
            let mut new_blocks = Vec::with_capacity(3000);
            let mut max_m = [f64::NEG_INFINITY; 2];
            let mut max_s = [f64::NEG_INFINITY; 2];
            for block in 0..3000u64 {
                let frames =
                    (u64::from(rate) * (block + 1) / 100 - u64::from(rate) * block / 100) as usize;
                let mut pcm = Vec::with_capacity(frames * channels as usize);
                for _ in 0..frames * channels as usize {
                    seed ^= seed << 13;
                    seed ^= seed >> 7;
                    seed ^= seed << 17;
                    pcm.push(((seed >> 11) as f64 / ((1u64 << 53) as f64) - 0.5) * 0.3);
                }
                let started = std::time::Instant::now();
                old.add_frames_f64(&pcm).unwrap();
                let mut old_tp = [0.0_f64; 2];
                for ch in 0..channels {
                    old_tp[ch as usize] = old.prev_true_peak(ch).unwrap();
                }
                old_blocks.push(started.elapsed().as_secs_f64());
                let started = std::time::Instant::now();
                let mut loose = [0.0_f64; 2];
                for cell in 0..10u64 {
                    let a = (u64::from(rate) * (block * 10 + cell) / 1000
                        - u64::from(rate) * block / 100) as usize
                        * channels as usize;
                    let b = (u64::from(rate) * (block * 10 + cell + 1) / 1000
                        - u64::from(rate) * block / 100) as usize
                        * channels as usize;
                    new.add_frames_f64(&pcm[a..b]).unwrap();
                    for ch in 0..channels {
                        loose[ch as usize] =
                            loose[ch as usize].max(new.prev_true_peak(ch).unwrap());
                    }
                }
                new_blocks.push(started.elapsed().as_secs_f64());
                same(
                    old.loudness_momentary_cached(),
                    new.loudness_momentary_cached(),
                );
                same(
                    old.loudness_shortterm_cached(),
                    new.loudness_shortterm_cached(),
                );
                same(old.loudness_global(), new.loudness_global());
                same(old.loudness_range(), new.loudness_range());
                for ch in 0..channels {
                    assert_eq!(old_tp[ch as usize].to_bits(), loose[ch as usize].to_bits());
                    same(old.true_peak(ch), new.true_peak(ch));
                }
                for (i, e) in [&old, &new].iter().enumerate() {
                    if let Ok(v) = e.loudness_momentary_cached() {
                        max_m[i] = max_m[i].max(v);
                    }
                    if let Ok(v) = e.loudness_shortterm_cached() {
                        max_s[i] = max_s[i].max(v);
                    }
                }
                assert_eq!(max_m[0].to_bits(), max_m[1].to_bits());
                assert_eq!(max_s[0].to_bits(), max_s[1].to_bits());
            }
            // The fastest tenth, not the sum or the middle: another program on the
            // machine can only lengthen a block, and under a load of 25 to 60 it reaches
            // more than half of them. The same code took 0.99 to 1.14 by the middle block.
            let undisturbed = |blocks: &mut Vec<f64>| {
                blocks.sort_by(f64::total_cmp);
                blocks[blocks.len() / 10] * 100.
            };
            let (old_cost, new_cost) = (undisturbed(&mut old_blocks), undisturbed(&mut new_blocks));
            println!(
                "N1886 partition {rate} {channels}: old={old_cost:.6}s/s new={new_cost:.6}s/s"
            );
            costs.push((rate, channels, old_cost, new_cost));
        }
    }
    // Ten calls instead of one cost a fixed amount each. At 44.1 kHz mono the block itself is
    // so cheap that the calls alone reached 14% on an Intel Mac: 0.00019 s for a second of
    // audio. More than 10% is a failure only when it is also more than 0.03% of one core.
    if !cfg!(debug_assertions) {
        for (rate, channels, old_cost, new_cost) in costs {
            assert!(
                new_cost <= old_cost * 1.10 || new_cost - old_cost <= 0.0003,
                "N1886 release timing: rate={rate} channels={channels} old={old_cost} new={new_cost}"
            );
        }
    }
}

//! A delayed PCM chain, with independent node clocks and the real producer conversion.
use super::*;
use crate::{
    channel_layout::ChannelLayout, new_record_take_tracker, MeterClockStart, MeterSession,
    PresentationLatencySamples, PresentationLatencySource, RecordTakeTracker,
};

const RATE: u32 = 48_000;
const BLOCK: usize = 512;

fn signal(sample: i64) -> f64 {
    if sample < 0 {
        return 0.0;
    }
    // A changing envelope makes a wrong-time subtraction visible; a steady sine would hide it.
    let level = 0.025 + 0.15 * ((sample / 2053) % 7) as f64 / 6.0;
    level * (std::f64::consts::TAU * 997.0 * sample as f64 / f64::from(RATE)).sin()
}

fn push(
    session: &mut MeterSession,
    tracker: &RecordTakeTracker,
    received: u64,
    raw: i64,
    latency: PresentationLatencySamples,
    audio: &[f64],
) {
    if received == 0 {
        tracker.note_transport_start(raw);
    }
    tracker.note_capture_window_with_clocks_boundary(
        true,
        raw,
        BLOCK as u64,
        CaptureClockSource::ProjectTimeline,
        latency,
        crate::AuxiliaryClockSamples::default(),
        false,
    );
    let point = tracker
        .clock_point_for_captured_frame(received + 1)
        .unwrap();
    assert!(session.push_active_at(
        audio,
        MeterClockStart {
            playback_start: tracker.transport_start_before(received).and_then(|raw| {
                crate::record_take::wav_presentation_position_samples(raw, latency.output)
            }),
            position_samples: Some(point.position_samples - 1),
            epoch: Some(point.epoch),
            source: point.source,
            presentation_latency: point.presentation_latency,
            ..Default::default()
        }
    ));
}

#[test]
fn delayed_pcm_with_reported_latency_compares_the_same_audio_windows() {
    delayed_chain(true, 4096);
}

#[test]
fn shifted_node_clocks_without_latency_proof_do_not_make_delta() {
    for delay in [4096, 1, 4800] {
        delayed_chain(false, delay);
    }
}

#[test]
fn aligned_node_clocks_without_optional_latency_keep_their_delta() {
    delayed_chain(false, 0);
}

fn delayed_chain(reported: bool, delay: usize) {
    for layout in [ChannelLayout::mono(), ChannelLayout::stereo()] {
        let channels = layout.channel_count();
        let pre = Arc::new(Mutex::new(
            MeterSession::new_in_epoch(RATE, layout, 1).unwrap(),
        ));
        let post = Arc::new(Mutex::new(
            MeterSession::new_in_epoch(RATE, layout, 2).unwrap(),
        ));
        let pre_exchange = MeterDeltaHistoryExchange::new(RATE, Arc::clone(&pre));
        let post_exchange = MeterDeltaHistoryExchange::new(RATE, Arc::clone(&post));
        let fixture = tempfile::tempdir().unwrap();
        let instance = fixture.path().join("project/pre");
        std::fs::create_dir_all(&instance).unwrap();
        let pre_json = instance.join("pre.json");
        std::fs::write(&pre_json, br#"{"instance_id":"pre","watch_owner_id":"pre-owner","signal_state":"active","daw_session_id":"fixture"}"#).unwrap();
        let target =
            crate::meter_delta_history::chain_exchange_tests::bound_target(&pre_json).unwrap();
        let pre_tracker = new_record_take_tracker();
        let post_tracker = new_record_take_tracker();
        let mut delayed = VecDeque::from(vec![0.0; delay]);
        let latency = |output| {
            if reported {
                PresentationLatencySamples {
                    source: PresentationLatencySource::Vst3,
                    input: Some(0),
                    output: Some(output),
                }
            } else {
                PresentationLatencySamples::default()
            }
        };
        let mut state = TimeComparisonState::default();
        let mut history = MeterHistory::new();
        let mut comparisons = 0;
        for block in 0..420 {
            let received = block * BLOCK;
            let mut pre_audio = Vec::with_capacity(BLOCK * channels);
            let mut post_audio = Vec::with_capacity(BLOCK * channels);
            for sample in received..received + BLOCK {
                let input = signal(sample as i64);
                delayed.push_back(input);
                let output = delayed.pop_front().unwrap();
                pre_audio.extend(std::iter::repeat_n(input, channels));
                post_audio.extend(std::iter::repeat_n(output * 0.5, channels));
            }
            // PRE's downstream delay is part of its raw node clock. POST's position describes
            // the delayed content delivered now. Only the reported conversion may remove it.
            push(
                &mut pre.lock().unwrap(),
                &pre_tracker,
                received as u64,
                received as i64 + delay as i64,
                latency(delay as u32),
                &pre_audio,
            );
            push(
                &mut post.lock().unwrap(),
                &post_tracker,
                received as u64,
                received as i64 - delay as i64,
                latency(0),
                &post_audio,
            );
            let publication = {
                let session = pre.lock().unwrap();
                TimePublication {
                    span: session.time_source_span(),
                    points: session
                        .time_raw_tail(32)
                        .into_iter()
                        .map(|p| p.wire)
                        .collect(),
                }
            };
            state.ingest(
                Some(&publication),
                &post.lock().unwrap().time_raw_tail(64),
                &mut history,
            );
            if block % 16 == 0 {
                pre_exchange
                    .service_pre_endpoint("pre", "fixture", "pre-owner", &instance)
                    .unwrap();
                post_exchange.service_post_endpoint(Some(target.clone()));
                let exchanged = post_exchange.recent(MeterHistoryResolution::Hz10, 64);
                if !reported && delay != 0 {
                    assert!(
                        received < 192000 || exchanged.is_empty(),
                        "legacy history accepted an unproven offset"
                    );
                } else if received >= 192000 {
                    let point = exchanged.last().unwrap();
                    assert!((point.lufs_m.mean.unwrap() - 20.0 * 0.5_f64.log10()).abs() < 0.03);
                }
            }
            if !reported && delay != 0 {
                assert!(
                    state.point.is_none(),
                    "unproven {delay}-sample offset was paired"
                );
                assert!(
                    history
                        .recent(MeterHistoryResolution::Hz10, 64)
                        .iter()
                        .all(|point| point.lufs_m.mean.is_none() && point.true_peak.mean.is_none()),
                    "unproven {delay}-sample offset created finite history"
                );
            } else if received >= 192000 {
                let point = state
                    .point
                    .as_ref()
                    .expect("the qualified chain must compare");
                for metric in [0, 1, 2] {
                    let expected = 20.0 * 0.5_f64.log10();
                    assert!(
                        (point.wire.values[metric].unwrap() - expected).abs() < 0.03,
                        "metric {metric}, delay {delay}: {:?}",
                        point.wire.values
                    );
                }
                assert!(point.wire.values[3].unwrap().abs() < 0.03);
                assert!(point.wire.crest.unwrap().abs() < 0.03);
                comparisons += 1;
            }
        }
        if reported || delay == 0 {
            assert!(comparisons > 10);
        }
        assert!(post.lock().unwrap().snapshot().current.lufs_m.is_some());
        assert!(post.lock().unwrap().snapshot().summary.lufs_i.is_some());
    }
}

// N1752: separate PRE/POST chunk sizes, physical delay and -3.7 dB, with exact
// host latency proof. Existing tests above are retained. Native device absent.
#[test]
fn n1752_rate_delay_block_matrix() {
    for rate in [44_100_u32, 48_000, 96_000, 192_000] {
        for delay in [0_usize, 1, 63, 4096, 48_000] {
            for (pre_block, post_block) in [(32_usize, 512_usize), (512, 64), (1024, 2048)] {
                let expected = -3.7_f64;
                let scale = 10_f64.powf(expected / 20.);
                let layout = ChannelLayout::stereo();
                let mut pre = MeterSession::new_in_epoch(rate, layout, 1).unwrap();
                let mut post = MeterSession::new_in_epoch(rate, layout, 2).unwrap();
                let pre_tracker = new_record_take_tracker();
                let post_tracker = new_record_take_tracker();
                let mut state = TimeComparisonState::default();
                let mut history = MeterHistory::new();
                let source = |sample: i64, channel: usize| {
                    if sample < 0 {
                        return 0.;
                    }
                    let t = sample as f64 / f64::from(rate);
                    let level = 0.08 + 0.12 * (0.5 + 0.5 * (t * 5.03).sin());
                    level
                        * ((std::f64::consts::TAU * 997. * t + channel as f64 * 0.2).sin()
                            + 0.13 * (std::f64::consts::TAU * 2709. * t).sin())
                };
                let feed = |session: &mut MeterSession,
                            tracker: &RecordTakeTracker,
                            received: usize,
                            count: usize,
                            is_post: bool| {
                    let raw = received as i64
                        + if is_post {
                            -(delay as i64)
                        } else {
                            delay as i64
                        };
                    let latency = PresentationLatencySamples {
                        source: PresentationLatencySource::Vst3,
                        input: Some(0),
                        output: Some(if is_post { 0 } else { delay as u32 }),
                    };
                    if received == 0 {
                        tracker.note_transport_start(raw);
                    }
                    tracker.note_capture_window_with_clocks_boundary(
                        true,
                        raw,
                        count as u64,
                        CaptureClockSource::ProjectTimeline,
                        latency,
                        crate::AuxiliaryClockSamples::default(),
                        false,
                    );
                    let point = tracker
                        .clock_point_for_captured_frame(received as u64 + 1)
                        .unwrap();
                    let mut audio = Vec::with_capacity(count * 2);
                    for frame in received..received + count {
                        let content = frame as i64 - if is_post { delay as i64 } else { 0 };
                        for ch in 0..2 {
                            audio.push(source(content, ch) * if is_post { scale } else { 1. });
                        }
                    }
                    assert!(session.push_active_at(
                        &audio,
                        MeterClockStart {
                            playback_start: tracker
                                .transport_start_before(received as u64)
                                .and_then(|r| {
                                    crate::record_take::wav_presentation_position_samples(
                                        r,
                                        latency.output,
                                    )
                                }),
                            position_samples: Some(point.position_samples - 1),
                            epoch: Some(point.epoch),
                            source: point.source,
                            presentation_latency: point.presentation_latency,
                            ..Default::default()
                        }
                    ));
                };
                let cap = rate as usize * 8;
                let mut p = 0;
                let mut q = 0;
                let mut compared = 0;
                while p < cap || q < cap {
                    if p < cap && (q >= cap || p <= q) {
                        let count = pre_block.min(cap - p);
                        feed(&mut pre, &pre_tracker, p, count, false);
                        p += count;
                    } else {
                        let count = post_block.min(cap - q);
                        feed(&mut post, &post_tracker, q, count, true);
                        q += count;
                    }
                    // Avoid redundant ingestion if neither side reached 100ms.
                    if p.min(q) < rate as usize * 4 + delay {
                        continue;
                    }
                    let publication = TimePublication {
                        span: pre.time_source_span(),
                        points: pre.time_raw_tail(32).into_iter().map(|v| v.wire).collect(),
                    };
                    let post_tail = post.time_raw_tail(64);
                    let last = state.point.as_ref().map(|v| v.wire.observed);
                    state.ingest(Some(&publication), &post_tail, &mut history);
                    if let Some(point) = state
                        .point
                        .as_ref()
                        .filter(|point| Some(point.wire.observed) != last)
                    {
                        let mut failures = 0;
                        // 4 は PLR。曲全体の値で、同じ窓だと示せないので差を出さない。
                        for (idx, want, tol) in [
                            (0, Some(expected), 0.1),
                            (1, Some(expected), 0.1),
                            (2, Some(expected), 0.1),
                            (3, Some(0.), 0.1),
                            (4, None, 0.),
                            (5, Some(0.), 0.01),
                        ] {
                            let got = point.wire.values[idx];
                            let ok = match want {
                                Some(want) => got.is_some_and(|v| (v - want).abs() <= tol),
                                None => got.is_none(),
                            };
                            failures += usize::from(!ok);
                            println!("DELTA\t{rate}\t{delay}\t{pre_block}/{post_block}\t{idx}\t{want:?}\t{got:?}\t{}",if ok{"PASS"}else{"OUT"});
                        }
                        let ok = point.wire.crest.is_some_and(|v| v.abs() <= 0.1);
                        println!(
                            "DELTA\t{rate}\t{delay}\t{pre_block}/{post_block}\tcrest\t0\t{:?}\t{}",
                            point.wire.crest,
                            if ok { "PASS" } else { "OUT" }
                        );
                        assert_eq!(failures + usize::from(!ok), 0);
                        compared += 1;
                    }
                }
                assert!(
                    compared > 5,
                    "insufficient matched windows {rate} {delay} {pre_block}/{post_block}"
                );
                // A missing PRE is not a finite delta from the last old value.
                state.ingest(None, &post.time_raw_tail(64), &mut history);
                assert!(state.point.is_none());
            }
        }
    }
}

// N1876: retain actual MeterSession/TimeComparisonState entry points, with
// the same changing-envelope topology as delayed_chain. A recognized but
// incorrect report is deliberately not called a matched physical window.
#[test]
fn n1876_reported_physical_delay_grid_sound_diagnostic() {
    for delay in [0_usize, 1, 480, 4800, 48_000, 144_000] {
        for (name, declared) in [
            ("absent", None),
            ("equal", Some(delay)),
            ("half", Some(delay / 2)),
            ("double", Some(2 * delay)),
        ] {
            let layout = ChannelLayout::mono();
            let mut pre = MeterSession::new_in_epoch(RATE, layout, 1).unwrap();
            let mut post = MeterSession::new_in_epoch(RATE, layout, 2).unwrap();
            let pre_tracker = new_record_take_tracker();
            let post_tracker = new_record_take_tracker();
            let mut state = TimeComparisonState::default();
            let mut history = MeterHistory::new();
            let latency = |value: Option<usize>| {
                value.map_or_else(PresentationLatencySamples::default, |output| {
                    PresentationLatencySamples {
                        source: PresentationLatencySource::Vst3,
                        input: Some(0),
                        output: Some(output as u32),
                    }
                })
            };
            let mut count = 0;
            let mut max_error = 0.0_f64;
            let mut shifted_error = 0.0_f64;
            // BS.1770-5 Annex 1 reference 48k. Independent f64 recurrence,
            // no meter/session coefficients or values copied into expected.
            let frames = (delay / BLOCK + 680) * BLOCK;
            let mut x = (0..frames).map(|i| signal(i as i64)).collect::<Vec<_>>();
            for (b, a) in [
                (
                    [1.53512485958697, -2.69169618940638, 1.19839281085285],
                    [1., -1.69065929318241, 0.73248077421585],
                ),
                ([1., -2., 1.], [1., -1.99004745483398, 0.99007225036621]),
            ] {
                let (mut x1, mut x2, mut y1, mut y2) = (0., 0., 0., 0.);
                for sample in &mut x {
                    let input = *sample;
                    let y = b[0] * input + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2;
                    x2 = x1;
                    x1 = input;
                    y2 = y1;
                    y1 = y;
                    *sample = y;
                }
            }
            let mut prefix = vec![0.];
            for v in x {
                prefix.push(prefix.last().copied().unwrap() + v * v);
            }
            let reference = |end: usize, n: usize| (prefix[end] - prefix[end - n]) / n as f64;
            for block in 0..(delay / BLOCK + 680) {
                let pos = block * BLOCK;
                let a = (pos..pos + BLOCK)
                    .map(|i| signal(i as i64))
                    .collect::<Vec<_>>();
                let b = (pos..pos + BLOCK)
                    .map(|i| 0.5 * signal(i as i64 - delay as i64))
                    .collect::<Vec<_>>();
                push(
                    &mut pre,
                    &pre_tracker,
                    pos as u64,
                    pos as i64 + delay as i64,
                    latency(declared),
                    &a,
                );
                push(
                    &mut post,
                    &post_tracker,
                    pos as u64,
                    pos as i64 - delay as i64,
                    latency(declared.map(|_| 0)),
                    &b,
                );
                let publication = TimePublication {
                    span: pre.time_source_span(),
                    points: pre.time_raw_tail(32).into_iter().map(|p| p.wire).collect(),
                };
                state.ingest(Some(&publication), &post.time_raw_tail(64), &mut history);
                if pos > delay + 192_000 {
                    if let Some(value) = state.point.as_ref().and_then(|p| p.wire.values[0]) {
                        count += 1;
                        let pre_end =
                            state.paired_pre.expect("paired PRE receipt").observed as usize;
                        let post_end = state.point.as_ref().unwrap().wire.observed as usize - delay;
                        let n = 19_200;
                        let exact =
                            10. * (0.25 * reference(post_end, n) / reference(pre_end, n)).log10();
                        shifted_error = shifted_error.max((value - exact).abs());
                        assert!((value-exact).abs()<0.1,"shifted physical receipt {delay}/{name}/{pre_end}/{post_end}: {value}/{exact}");
                        max_error = max_error.max((value - 20. * 0.5_f64.log10()).abs());
                    }
                }
            }
            println!(
                "N1876_SOUND,{delay},{name},{declared:?},{count},{max_error:.9},{shifted_error:.9}"
            );
            // Only physically correct metadata or the exact zero-latency path
            // is asserted as a valid pairing; mismatches are diagnostic until
            // the supervisor sets the live host-clock contract.
            if declared == Some(delay) || (declared.is_none() && delay == 0) {
                assert!(
                    count > 10 && max_error < 0.03,
                    "{delay}/{name}/{count}/{max_error}"
                );
            } else if declared.is_none() {
                assert_eq!(count, 0, "missing latency unexpectedly paired");
            }
        }
    }
}

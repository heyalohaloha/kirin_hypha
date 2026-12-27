//! Physical delay rather than pretending that project clock arithmetic proves waveform identity.
use super::*;

const BLOCK: usize = 512;
const DECLARED_DELAY: usize = 480;

fn push(meter: &mut MeterSession, samples: &[f64], project: i64, binding: W5Binding, post: bool) {
    let initial = START - if post { DECLARED_DELAY as i64 } else { 0 };
    let identity = W5MeterIdentity {
        pre_owner: binding.pre_owner,
        pre_run: 4,
        pre_pdc_generation: 7,
        post_pdc_generation: if post { 9 } else { 0 },
        selected_post: post.then_some((binding, TICKET)),
        local_ring: if post { 2 } else { 1 },
        local_capture_epoch: if post { 2 } else { 1 },
        local_run: 2,
        local_clock_revision: 1,
        local_format_generation: 1,
        rate: RATE,
        channels: 2,
    };
    assert!(
        meter.push_active_at_with_w5(samples, clock(project, initial), |tracker, count| tracker
            .accept_active(
                count,
                Some(W5ActiveSpan {
                    identity,
                    project_start: project,
                    pre_processing_start: project + DECLARED_DELAY as i64,
                }),
            ),)
    );
}

#[test]
fn w5_linear_physical_fifo_real_meter_worker_and_sidecar() {
    for (actual_delay, gain) in [(480, 1.0_f64), (480, 0.5), (481, 0.5)] {
        let temp = tempfile::tempdir().unwrap();
        let pre_json = temp.path().join("pre.json");
        fs::write(
            &pre_json,
            r#"{"instance_id":"p","daw_session_id":"d","watch_owner_id":"o","signal_state":"active"}"#,
        )
        .unwrap();
        let pre = Arc::new(Mutex::new(
            MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 1).unwrap(),
        ));
        let post = Arc::new(Mutex::new(
            MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 2).unwrap(),
        ));
        let binding = W5Binding {
            host_incarnation: [1, 2],
            post_owner: [3, 4],
            pre_owner: [5, 6],
            binding_revision: 3,
            claim: 1.0_f64.to_bits(),
            rate: RATE,
            channels: 2,
            pre_floor: 1,
        };
        let mut fifo = vec![[0.0_f64; 2]; actual_delay];
        let mut cursor = 0;
        let mut seed = 0x49b2_d91a_u32;
        for block in 0..308 {
            let mut a = [0.0; 2 * BLOCK];
            let mut b = [0.0; 2 * BLOCK];
            for (i, (pre_frame, post_frame)) in a
                .as_chunks_mut::<2>()
                .0
                .iter_mut()
                .zip(b.as_chunks_mut::<2>().0)
                .enumerate()
            {
                for (channel, (input, output)) in
                    pre_frame.iter_mut().zip(post_frame.iter_mut()).enumerate()
                {
                    seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                    let source = ((f64::from(seed >> 10) / 4_194_304.0 - 0.5)
                        * (0.1 + 0.2 * ((block * BLOCK + i) % 12_789) as f64 / 12_789.0))
                        as f32;
                    *input = if block * BLOCK + i < 1500 {
                        0.0
                    } else {
                        f64::from(source)
                    };
                    *output = gain * std::mem::replace(&mut fifo[cursor][channel], *input);
                }
                cursor = (cursor + 1) % actual_delay;
            }
            let native = START + (block * BLOCK) as i64;
            push(&mut pre.lock().unwrap(), &a, native, binding, false);
            push(
                &mut post.lock().unwrap(),
                &b,
                native - DECLARED_DELAY as i64,
                binding,
                true,
            );
        }

        for (expected_duration, long) in [(4 * STEP, false), (30 * STEP, true)] {
            let a = pre.lock().unwrap();
            let b = post.lock().unwrap();
            let (_, a) = a.latest_w5_measurement().unwrap();
            let (_, b) = b.latest_w5_measurement().unwrap();
            let (aw, bw, aseal, bseal) = if long {
                (a.long_3s, b.long_3s, a.long_seal, b.long_seal)
            } else {
                (a.short_400ms, b.short_400ms, a.short_seal, b.short_seal)
            };
            let (aw, bw) = (aw.unwrap(), bw.unwrap());
            assert_eq!(aw.project_end, bw.project_end);
            assert_eq!(aw.project_end - aw.start.project_start, expected_duration);
            assert_eq!(aw.start.project_start, bw.start.project_start);
            assert_eq!(aw.start.pre_processing_start, bw.start.pre_processing_start);
            assert_eq!(
                aseal.unwrap().contradicts(bseal.unwrap()),
                actual_delay == 481
            );
        }
        assert!(!pre
            .lock()
            .unwrap()
            .time_raw_latest()
            .unwrap()
            .wire
            .comparison_clock_proven(post.lock().unwrap().time_raw_latest().unwrap().wire));
        let pre_io = MeterDeltaHistoryExchange::new(RATE, pre);
        let post_io = MeterDeltaHistoryExchange::new(RATE, post);
        let target = MeterHistoryTarget::from_pre_json("p".into(), &pre_json)
            .unwrap()
            .with_post_binding(&uuid::Uuid::from_u64_pair(3, 4).to_string(), "post", 3, 1.0)
            .unwrap();
        pre_io
            .service_pre_endpoint("p", "d", "o", temp.path())
            .unwrap();
        let published = fs::read(temp.path().join(FILE)).unwrap();
        assert!(
            published.len() <= 64 * 1024,
            "optional digests within old bound"
        );
        let published = std::str::from_utf8(&published).unwrap();
        assert!(published.contains("short_seal") && published.contains("long_seal"));
        assert!(!published.contains("\"pcm\"") && !published.contains("raw_samples"));
        post_io.service_post_endpoint(Some(target.clone()));
        let delta = post_io.w5_level_delta(&binding, TICKET, Instant::now());
        if actual_delay == 480 {
            let delta = delta.unwrap();
            for index in [0, 1] {
                let expected = 20.0 * gain.log10();
                assert!((delta.values[index].unwrap() - expected).abs() <= 0.03);
            }
            assert_eq!(
                (delta.pre_pdc_generation, delta.post_pdc_generation),
                (7, 9)
            );
            assert!(post_io
                .w5_level_delta(&binding, TICKET + 1, Instant::now())
                .is_none());
        } else {
            assert!(
                delta.is_none(),
                "declared 480 but real FIFO 481 cannot give LEVEL Delta"
            );
            // Negative/control pair: all the same current host and ordinary Watch facts,
            // but no waveform counterproof is known to the reader. This is a synthetic
            // legacy-format read of the fixture's private temp file, never product output.
            let mut baseline: serde_json::Value = serde_json::from_str(published).unwrap();
            for point in baseline["points"].as_array_mut().unwrap() {
                let point = point.as_object_mut().unwrap();
                point.remove("short_seal");
                point.remove("long_seal");
            }
            fs::write(
                temp.path().join(FILE),
                serde_json::to_vec(&baseline).unwrap(),
            )
            .unwrap();
            post_io.service_post_endpoint(Some(target));
            assert!(post_io.w5_level_delta(&binding, TICKET, Instant::now()).is_some(),
                "without the exact contradiction, the same declared native coverage would allow a value");
        }
    }
}

#[test]
fn first_linear_400ms_window_checks_the_last_sample_of_the_grid_start_fragment() {
    let mut pre = MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 2).unwrap();
    let binding = W5Binding {
        host_incarnation: [1, 2],
        post_owner: [3, 4],
        pre_owner: [5, 6],
        binding_revision: 3,
        claim: 1.0_f64.to_bits(),
        rate: RATE,
        channels: 2,
        pre_floor: 1,
    };
    let mut state = 0x831a_079bu32;
    let xyz: Vec<_> = (0..(50 * BLOCK + 1) * 2)
        .map(|_| {
            state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            f64::from((state >> 10) as f32 / 4_194_304.0 - 0.5)
        })
        .collect();
    let post_pcm: Vec<_> = xyz.iter().map(|f| f * 0.5).collect();
    for i in 0..50 {
        let lo = i * BLOCK * 2;
        let hi = lo + BLOCK * 2;
        // The relocated clock starts 32 frames after a DAW 100 ms grid edge.
        // Both roles consume the genuine leading fragment, before the first
        // four full grid cells close. Test exactly that first window.
        let pos = START + 32 + (i * BLOCK) as i64;
        push(&mut pre, &xyz[lo + 2..hi + 2], pos, binding, false);
        push(&mut post, &post_pcm[lo..hi], pos, binding, true);
        if let (Some((_, a)), Some((_, b))) =
            (pre.latest_w5_measurement(), post.latest_w5_measurement())
        {
            assert_eq!(a.short_400ms.unwrap().project_end, START + 5 * STEP);
            assert_eq!(b.short_400ms.unwrap().project_end, START + 5 * STEP);
            assert!(
                a.short_seal.unwrap().contradicts(b.short_seal.unwrap()),
                "an actual +1 must not escape at the first complete product-shaped Meter window"
            );
            return;
        }
    }
    panic!("first same-position 400 ms window did not arrive");
}

/// 途中の 100 ms の升で位置が飛ぶ・数でない音が来ると、測定器はためた音を捨てる。
/// 帳簿も同じだけ捨てないと、その後の M と S の窓は二度とそろわない。
#[test]
fn w5_level_windows_return_after_a_cut_in_the_middle_of_a_cell() {
    let binding = W5Binding {
        host_incarnation: [1, 2],
        post_owner: [3, 4],
        pre_owner: [5, 6],
        binding_revision: 3,
        claim: 1.0_f64.to_bits(),
        rate: RATE,
        channels: 2,
        pre_floor: 1,
    };
    for warm_blocks in [300_i64, 301, 304] {
        for seek in [true, false] {
            let mut meter = MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 1).unwrap();
            let mut seed = 0x49b2_d91a_u32;
            let mut noise = || {
                (0..2 * BLOCK)
                    .map(|_| {
                        seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                        (f64::from(seed >> 10) / 4_194_304.0 - 0.5) * 0.3
                    })
                    .collect::<Vec<_>>()
            };
            for block in 0..warm_blocks {
                let at = START + block * BLOCK as i64;
                push(&mut meter, &noise(), at, binding, false);
            }
            assert!(meter.latest_w5_measurement().unwrap().1.long_3s.is_some());
            let resume = if seek {
                // 今の表示と同じ位置へ戻る普通の seek（直前の 1 block の頭）。DAW の境目の知らせで
                // 帳簿は先に retire される（meter_feed_gate）。測定器の音は残る事がある。
                meter.retire_w5();
                START + (warm_blocks - 1) * BLOCK as i64
            } else {
                assert!(!meter.push_active(&[f64::NAN; 2 * BLOCK]));
                START + (warm_blocks + 1) * BLOCK as i64
            };
            assert!(meter.latest_w5_measurement().is_none());
            let (mut first_short, mut first_long) = (None, None);
            for block in 0..330 {
                let at = resume + block * BLOCK as i64;
                push(&mut meter, &noise(), at, binding, false);
                let end = at + BLOCK as i64;
                if let Some((_, windows)) = meter.latest_w5_measurement() {
                    for (first, window) in [
                        (&mut first_short, windows.short_400ms),
                        (&mut first_long, windows.long_3s),
                    ] {
                        if let Some(window) = window {
                            assert!(window.start.project_start >= resume, "切れ目の前を含まない");
                            first.get_or_insert(end - resume);
                        }
                    }
                }
            }
            // 窓の長さ＋升の端数 1 つ＋1 block の内に戻る。
            let within = |first: Option<i64>, cells: i64| {
                first
                    .is_some_and(|at| at >= cells * STEP && at <= (cells + 1) * STEP + BLOCK as i64)
            };
            assert!(
                within(first_short, 4),
                "M {warm_blocks} {seek} {first_short:?}"
            );
            assert!(
                within(first_long, 30),
                "S {warm_blocks} {seek} {first_long:?}"
            );
        }
    }
}

use super::*;

fn callbacks(n: usize, block: u32, accelerated: bool) -> Vec<CallbackLoad> {
    let rate = 48_000;
    let period = u64::from(block) * 1_000_000_000 / u64::from(rate);
    (0..n)
        .map(|i| {
            let pos = i as i64 * i64::from(block);
            let t = 1_000_000 + i as u64 * (if accelerated { period / 4 } else { period });
            CallbackLoad {
                expected: pos,
                pre_render: pos,
                post_render: pos,
                pre_project: 5, // stopped; only the render identity advances
                post_project: 5,
                pre_thread: 7,
                post_thread: 7,
                pre_started: t,
                pre_ns: t + 10,
                post_ns: t + 20,
                rate,
                frames: block,
            }
        })
        .collect()
}

#[test]
fn auto_cpu_counts_same_complete_sealed_window_at_seven_block_sizes() {
    for (frames, whole, used) in [
        (32, 6000, 200),
        (64, 3000, 200),
        (128, 1500, 200),
        (256, 750, 200),
        (512, 375, 200),
        (1024, 187, 187),
        (2048, 93, 93),
    ] {
        let span = 4 * 48_000;
        assert_eq!(span / u64::from(frames), whole);
        let expected = auto_cpu_expected_blocks(span, frames);
        assert_eq!(expected, Some(used));

        let valid = callbacks(used, frames, false);
        assert!(matches!(
            classify(&valid, 0, expected),
            Ok(HostScheduling::RealtimeWithoutLookahead)
        ));
        assert_eq!(classify(&valid[..used - 1], 0, expected).err(), Some(COUNT));

        let mut crossed = callbacks(used, frames, false);
        crossed[used / 2].post_thread = 99;
        assert_eq!(classify(&crossed, 0, expected).err(), Some(THREAD));

        let ahead = callbacks(used, frames, true);
        assert_eq!(classify(&ahead, 0, expected).err(), Some(LOOKAHEAD));

        let mut wrong = callbacks(used, frames, false);
        wrong[used / 2].post_render -= i64::from(frames);
        assert_eq!(classify(&wrong, 0, expected).err(), Some(BLOCK));

        let mut out_of_order = callbacks(used, frames, false);
        out_of_order[used / 2].pre_ns = out_of_order[used / 2].post_ns;
        assert_eq!(classify(&out_of_order, 0, expected).err(), Some(BLOCK));
    }
}

/// A host pool that gives each whole block to another worker.
fn rotating(n: usize, block: u32) -> Vec<CallbackLoad> {
    let mut blocks = callbacks(n, block, false);
    for (i, b) in blocks.iter_mut().enumerate() {
        b.pre_thread = 7 + i as u64 % 3;
        b.post_thread = b.pre_thread;
    }
    blocks
}

#[test]
fn auto_cpu_accepts_a_pool_that_moves_whole_blocks_between_workers() {
    let expected = auto_cpu_expected_blocks(4 * 48_000, 512);
    let pool = rotating(200, 512);
    assert!(matches!(
        classify(&pool, 0, expected),
        Ok(HostScheduling::RealtimeWithoutLookahead)
    ));

    // Inside one block the thread may not change, pool or not.
    let mut crossed = rotating(200, 512);
    crossed[100].post_thread += 1;
    assert_eq!(classify(&crossed, 0, expected).err(), Some(THREAD));
    let mut unknown = rotating(200, 512);
    unknown[100].pre_thread = 0;
    unknown[100].post_thread = 0;
    assert_eq!(classify(&unknown, 0, expected).err(), Some(THREAD));

    // Two workers that overlap are not one chain after another.
    let mut overlap = rotating(200, 512);
    overlap[99].post_ns = overlap[100].pre_started;
    assert_eq!(classify(&overlap, 0, expected).err(), Some(BLOCK));

    let mut ahead = callbacks(200, 512, true);
    for (i, b) in ahead.iter_mut().enumerate() {
        b.pre_thread = 7 + i as u64 % 3;
        b.post_thread = b.pre_thread;
    }
    assert_eq!(classify(&ahead, 0, expected).err(), Some(LOOKAHEAD));
}

#[test]
fn auto_cpu_figures_do_not_depend_on_which_worker_took_the_block() {
    let figures = |blocks: &[CallbackLoad]| {
        let identity = |b: &CallbackLoad| HostBlockIdentity {
            pair_epoch: 1,
            callback_epoch: (b.expected + i64::from(b.frames)) as u64,
            sample_position: b.expected,
            sample_rate_hz: b.rate,
            frames: b.frames,
        };
        let edge = |b: &CallbackLoad, thread_key, monotonic_ns| TimingEvidence {
            block: identity(b),
            thread_key,
            timebase_key: 3,
            monotonic_ns,
            scheduling: HostScheduling::RealtimeWithoutLookahead,
        };
        let samples: Option<Vec<_>> = blocks
            .iter()
            .map(|b| {
                measure_interval(
                    edge(b, b.pre_thread, b.pre_ns),
                    edge(b, b.post_thread, b.post_ns),
                )
            })
            .collect();
        summarize_auto_warm(&samples?, &blocks.iter().map(identity).collect::<Vec<_>>())
    };
    let one = callbacks(200, 512, false);
    let pool = rotating(200, 512);
    assert!(figures(&one).is_some());
    assert_eq!(figures(&one), figures(&pool));
    let mut cold = callbacks(200, 512, false);
    cold[0].post_ns += 2_000_000;
    assert_eq!(figures(&one), figures(&cold));
    cold[0].post_thread += 1;
    assert_eq!(figures(&cold), None);
    let mut crossed = rotating(200, 512);
    crossed[100].post_thread += 1;
    assert_eq!(figures(&crossed), None);
}

#[test]
fn auto_cpu_counts_complete_blocks_and_never_counts_a_partial_tail() {
    assert_eq!(auto_cpu_expected_blocks(88 * 2048 - 1, 2048), None);
    assert_eq!(auto_cpu_expected_blocks(88 * 2048, 2048), Some(88));
    assert_eq!(auto_cpu_expected_blocks(4 * 48_000, 0), None);
    assert_eq!(auto_cpu_expected_blocks(192_000, 2048), Some(93));
    assert_eq!(
        classify(&callbacks(94, 2048, false), 0, Some(93)).err(),
        Some(COUNT)
    );
    assert_eq!(
        classify(&callbacks(93, 2048, false), OFFLINE, Some(93)).err(),
        Some(OFFLINE)
    );
}

/// The window is the whole sealed take, marker included, and it travels with
/// the count: the display checks the pair (AutoCpuWindowCount.cpp, same table).
#[test]
fn auto_cpu_counts_the_marker_with_the_programme() {
    let take = u64::from(kirin_measure::measure_probe_signal::SYNC_FRAMES) + 4 * 48_000;
    assert_eq!(take, 196_096);
    for (block, used) in [
        (512, Some(200)),
        (1024, Some(191)),
        (2048, Some(95)),
        (4096, None),
    ] {
        assert_eq!(auto_cpu_expected_blocks(take, block), used, "{block}");
    }
}

/// Microseconds between 512-frame callbacks of a stopped REAPER on a shared
/// WASAPI endpoint at 48 kHz (10.67 ms a block, endpoint clock 10 ms), read
/// from the host itself, 2026-12-25.
#[rustfmt::skip]
const SHARED_ENDPOINT_US: [u64; 64] = [
    11_073, 11_354, 5_937, 12_183, 18_141, 9_933, 10_985, 11_202,
    10_804, 7_092, 10_701, 11_554, 11_230, 6_271, 10_404, 11_475,
    12_076, 5_819, 11_052, 22_798, 6_087, 10_408, 10_952, 11_328,
    8_129, 8_288, 11_041, 10_203, 8_887, 9_772, 10_134, 10_290,
    11_754, 8_139, 19_796, 10_751, 10_747, 10_104, 10_495, 12_230,
    11_718, 5_484, 11_618, 10_985, 11_040, 5_173, 11_099, 11_092,
    10_500, 17_882, 10_119, 11_687, 11_146, 7_487, 9_967, 11_225,
    10_992, 6_550, 11_077, 10_066, 11_316, 10_770, 11_178, 11_485,
];

fn spaced(us: impl Iterator<Item = u64>) -> Vec<CallbackLoad> {
    let mut blocks = callbacks(200, 512, false);
    let mut t = 1_000_000;
    for (b, gap) in blocks.iter_mut().zip(us) {
        (b.pre_started, b.pre_ns, b.post_ns) = (t, t + 10, t + 20);
        t += gap * 1_000;
    }
    blocks
}

#[test]
fn auto_cpu_reads_a_shared_endpoint_and_still_refuses_a_host_that_runs_ahead() {
    let expected = auto_cpu_expected_blocks(4 * 48_000, 512);
    let shared = spaced(SHARED_ENDPOINT_US.iter().copied().cycle());
    assert!(matches!(
        classify(&shared, 0, expected),
        Ok(HostScheduling::RealtimeWithoutLookahead)
    ));

    // The same average, but two, four or eight blocks computed back to back.
    for group in [2_u64, 4, 8] {
        let burst = spaced((0..).map(move |i: u64| {
            if i % group == group - 1 {
                10_667 * group - 300 * (group - 1)
            } else {
                300
            }
        }));
        assert_eq!(classify(&burst, 0, expected).err(), Some(LOOKAHEAD));
    }

    // A few blocks that were not paced at all are enough to refuse the take.
    let hurried = spaced((0..).map(|i: u64| if i % 50 == 7 { 2_600 } else { 10_667 }));
    assert_eq!(classify(&hurried, 0, expected).err(), Some(LOOKAHEAD));
    let uneven = spaced((0..).map(|i: u64| if i % 50 == 7 { 2_700 } else { 10_667 }));
    assert!(classify(&uneven, 0, expected).is_ok());
}

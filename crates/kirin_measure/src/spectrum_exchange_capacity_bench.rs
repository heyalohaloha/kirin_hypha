//! Paced, synthetic FREQ capacity measurement. No DAW, wrapper, or renderer runs here.
use super::*;
use crate::{
    analysis_lease::analysis_slot_paths, channel_layout::ChannelLayout,
    spectrum_runtime::SpectrumRuntimeStats,
};

const RATE: u32 = 48_000;
const BLOCK: usize = 256;
const WARM_BLOCKS: usize = 375;
const SAMPLE_BLOCKS: usize = 1_875;
const WATCHDOG: Duration = Duration::from_secs(10);

struct Pair {
    index: usize,
    pre: Arc<SpectrumCoordinator>,
    post: Arc<SpectrumCoordinator>,
    pre_audio: Arc<SpectrumRuntime>,
    post_audio: Arc<SpectrumRuntime>,
    target: SpectrumTarget,
}

impl Pair {
    fn new(root: &Path, index: usize, lease_paths: &[PathBuf]) -> Self {
        let pre_json = root.join(format!("pair-{index}")).join("pre.json");
        fs::create_dir_all(pre_json.parent().unwrap()).unwrap();
        crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
        let target = SpectrumTarget::from_pre_json("pre".to_owned(), &pre_json).unwrap();
        let pre_audio = SpectrumRuntime::new(RATE, ChannelLayout::stereo());
        let post_audio = SpectrumRuntime::new(RATE, ChannelLayout::stereo());
        let pre = SpectrumCoordinator::new(RATE, Arc::clone(&pre_audio));
        let post = SpectrumCoordinator::new_with_lease(
            RATE,
            Arc::clone(&post_audio),
            AnalysisLease::at_paths(lease_paths.iter().cloned()),
        );
        post.set_post_visible(true);
        Self {
            index,
            pre,
            post,
            pre_audio,
            post_audio,
            target,
        }
    }

    fn bootstrap(&self, pre: &[f32], post: &[f32]) {
        // Use the existing endpoint lifecycle. Both workers then exchange at their normal
        // cadence; no filesystem exchange is run by the paced audio producer.
        self.post
            .service_post_endpoint("post", Some(self.target.clone()), "Synthetic");
        self.pre
            .service_pre_endpoint("pre", &self.target.instance_dir);
        for runtime in [&self.pre_audio, &self.post_audio] {
            assert!(runtime.is_enabled(), "pair {} was not admitted", self.index);
            // This setup/measurement driver is the sole producer and has not queued audio yet.
            assert!(unsafe { runtime.input_drained_for_test() });
        }
        self.push(pre, post, 0);
        for runtime in [&self.pre_audio, &self.post_audio] {
            assert!(
                runtime.wait_for_input_for_test(WATCHDOG),
                "bootstrap descriptor did not complete"
            );
            assert!(runtime.stats().worker_running);
        }
    }

    fn push(&self, pre: &[f32], post: &[f32], position: i64) {
        for (side, runtime, pcm) in [
            ("PRE", &self.pre_audio, pre),
            ("POST", &self.post_audio, post),
        ] {
            if !runtime.push_block_from_audio(pcm, 2, Some(position)) {
                panic!(
                    "pair {} {side} ingress refused at sample {position}: {:?}, last_position={:?}",
                    self.index,
                    runtime.stats(),
                    runtime.latest_presentation_end(),
                );
            }
        }
    }

    fn read_pair(&self) -> (SpectrumRuntimeStats, SpectrumRuntimeStats) {
        for runtime in [&self.pre_audio, &self.post_audio] {
            assert!(runtime.wait_for_input_for_test(WATCHDOG));
        }
        // These receipts bracket (and never contribute to) the timed input loop.
        // The exact PRE publishes before the POST makes the final read.
        for coordinator in [&self.pre, &self.post] {
            let ticket = coordinator
                .request_exchange_tick_for_test()
                .expect("exchange worker missing");
            assert!(coordinator.wait_exchange_tick_for_test(ticket, WATCHDOG));
        }
        let matched = self.post.view.lock().unwrap();
        let frame = matched
            .post_spectrum
            .as_ref()
            .expect("POST produced no FULL spectrum");
        assert_eq!(matched.status, SpectrumViewStatus::Active);
        assert!(
            matched.difference.is_some(),
            "the exact PRE/POST pair is absent"
        );
        assert_eq!((frame.fft_size, frame.aperture_samples), (8_192, 4_096));
        let pre = self.pre_audio.stats();
        let post = self.post_audio.stats();
        assert!(pre.enabled && post.enabled);
        (pre, post)
    }
}

impl Drop for Pair {
    fn drop(&mut self) {
        self.post.shutdown();
        self.pre.shutdown();
        self.post_audio.shutdown_and_join();
        self.pre_audio.shutdown_and_join();
    }
}

fn cpu_seconds() -> f64 {
    let mut usage = std::mem::MaybeUninit::<libc::rusage>::uninit();
    // The OS initializes the process total on success, including CPU time of all worker threads.
    let rc = unsafe { libc::getrusage(libc::RUSAGE_SELF, usage.as_mut_ptr()) };
    assert_eq!(rc, 0, "process CPU time unavailable");
    let usage = unsafe { usage.assume_init() };
    let seconds = |t: libc::timeval| t.tv_sec as f64 + t.tv_usec as f64 / 1_000_000.0;
    seconds(usage.ru_utime) + seconds(usage.ru_stime)
}

fn pace_until(deadline: Instant) {
    while let Some(remainder) = deadline.checked_duration_since(Instant::now()) {
        // Timing is part of the measured workload, not a timer used to infer a test state.
        std::thread::park_timeout(remainder);
    }
}

#[derive(Clone, Copy)]
enum Slots {
    Product,
    EightInFixture,
}

fn run(pairs: usize, slots: Slots, pre_tone: &[f32], post_tone: &[f32]) -> f64 {
    let temp = tempfile::tempdir().unwrap();
    let lease_paths = match slots {
        Slots::Product => analysis_slot_paths(temp.path(), "analysis").to_vec(),
        // These private temp paths exist in this ignored test only; the shipping limit is untouched.
        Slots::EightInFixture => (0..8)
            .map(|index| temp.path().join(format!("fixture-analysis.{index}.lease")))
            .collect(),
    };
    assert!(pairs <= lease_paths.len());
    let pairs = (0..pairs)
        .map(|index| Pair::new(temp.path(), index, &lease_paths))
        .collect::<Vec<_>>();
    for pair in &pairs {
        pair.bootstrap(&pre_tone[..BLOCK * 2], &post_tone[..BLOCK * 2]);
    }
    let feed = |start: usize, count: usize| {
        let t0 = Instant::now();
        for index in 0..count {
            let block = start + index;
            let position = block * BLOCK;
            let tone = position % (pre_tone.len() / 2);
            let segment = tone * 2..(tone + BLOCK) * 2;
            let deadline =
                t0 + Duration::from_secs_f64(((index + 1) * BLOCK) as f64 / f64::from(RATE));
            assert!(Instant::now() <= deadline,
                "pairs={} block={block} missed callback before ingress; no catch-up audio is emitted",
                pairs.len());
            for pair in &pairs {
                pair.push(
                    &pre_tone[segment.clone()],
                    &post_tone[segment.clone()],
                    position as i64,
                );
            }
            assert!(
                Instant::now() <= deadline,
                "pairs={} block={block} missed callback after ingress",
                pairs.len()
            );
            pace_until(deadline);
        }
        t0.elapsed()
    };

    // Follow the probe with contiguous samples, without enqueueing a catch-up burst.
    let _ = feed(1, WARM_BLOCKS);
    let before = pairs.iter().map(Pair::read_pair).collect::<Vec<_>>();
    let started_cpu = cpu_seconds();
    let elapsed = feed(1 + WARM_BLOCKS, SAMPLE_BLOCKS);
    let cpu = cpu_seconds() - started_cpu;
    let observed = pairs.iter().map(Pair::read_pair).collect::<Vec<_>>();
    let frames = observed
        .iter()
        .zip(&before)
        .enumerate()
        .map(|(index, ((pre, post), (old_pre, old_post)))| {
            let validate = |side, now: &SpectrumRuntimeStats, before: &SpectrumRuntimeStats| {
                assert_eq!(
                    now.pushed_blocks - before.pushed_blocks,
                    SAMPLE_BLOCKS as u64,
                    "pair {index} {side} accepted blocks"
                );
                assert_eq!(now.dropped_blocks, 0, "pair {index} {side} dropped blocks");
                now.analyzed_frames - before.analyzed_frames
            };
            (
                validate("PRE", pre, old_pre),
                validate("POST", post, old_post),
            )
        })
        .collect::<Vec<_>>();
    let percent = 100.0 * cpu / elapsed.as_secs_f64();
    eprintln!("FREQ 48k stereo 256, FFT8192/85.33ms: pairs={} wall_s={:.3} cpu_s={:.3} aggregate_core_pct={percent:.3} missed_block_deadlines=0 PRE_POST_frames={frames:?}",
        pairs.len(), elapsed.as_secs_f64(), cpu);
    assert!(
        frames.iter().all(|&(pre, post)| pre >= 270 && post >= 270),
        "analyzer was not continuously serving both sides"
    );
    percent
}

fn test_tones() -> (Vec<f32>, Vec<f32>) {
    if cfg!(debug_assertions) {
        panic!("use --release for CPU measurement");
    }
    let length = RATE as usize * 2; // 96,000 divisible by the test's 256-frame block size.
    assert_eq!(length % BLOCK, 0);
    let pre = (0..length)
        .flat_map(|index| {
            let phase = std::f32::consts::TAU * 997.0 * index as f32 / RATE as f32;
            [phase.sin() * 0.5, phase.cos() * 0.5]
        })
        .collect::<Vec<_>>();
    let post = pre.iter().map(|&sample| sample * 0.5).collect::<Vec<_>>();
    (pre, post)
}

#[test]
#[ignore = "dedicated release-mode Intel Mac synthetic capacity measurement"]
fn paced_full_freq_capacity_measures_both_pair_workers_at_one_two_and_three_slots() {
    let (pre, post) = test_tones();
    let baseline = run(0, Slots::Product, &pre, &post);
    let one = run(1, Slots::Product, &pre, &post);
    let two = run(2, Slots::Product, &pre, &post);
    let three = run(3, Slots::Product, &pre, &post);
    eprintln!(
        "FREQ baseline-adjusted aggregate core %: 1={:.3} 2={:.3} 3={:.3} additional 2->3={:.3}",
        one - baseline,
        two - baseline,
        three - baseline,
        three - two
    );
}

#[test]
#[ignore = "dedicated release-mode Intel Mac higher-count fixture; not a production capability"]
fn paced_full_freq_capacity_up_to_eight_pairs() {
    let (pre, post) = test_tones();
    let baseline = run(0, Slots::EightInFixture, &pre, &post);
    let mut failed = Vec::new();
    for pairs in [4, 6, 8] {
        // Each row owns a fresh set of workers and temp leases. A failed row does not yield a
        // capacity number, but does not conceal the independently measured rows after it.
        match std::panic::catch_unwind(|| run(pairs, Slots::EightInFixture, &pre, &post)) {
            Ok(cpu) => eprintln!(
                "FREQ fixture pairs={pairs} qualified=true baseline_adjusted_core_pct={:.3}",
                cpu - baseline,
            ),
            Err(_) => {
                eprintln!("FREQ fixture pairs={pairs} qualified=false (see assertion; no capacity credit)");
                failed.push(pairs);
            }
        }
    }
    assert!(
        failed.is_empty(),
        "unqualified FREQ fixture loads: {failed:?}"
    );
}

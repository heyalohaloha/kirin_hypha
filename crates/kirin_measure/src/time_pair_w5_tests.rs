//! Synthetic W5 acceptance: callback evidence, FIFO and existing TIME ingest, no host or trace.
//! Binding the display probe to the new production LEVEL-only reader is an integration step.
use super::*;
use crate::{
    channel_layout::ChannelLayout, new_record_take_tracker, AuxiliaryClockSamples,
    AuxiliaryClockSource, MeterClockStart, PresentationLatencySamples, PresentationLatencySource,
    RecordTakeTracker,
};

const RATE: u32 = 48_000;
const MIN_LONG_FRAMES: u64 = 3 * RATE as u64;
const TOLERANCE_DB: f64 = 0.03;

#[derive(Copy, Clone)]
enum Host {
    Reaper,
    Logic,
}

#[derive(Copy, Clone)]
enum Edge {
    Stable,
    ExtraPcmDelay(usize),
    RenderMismatch,
    UnreportedOffset(usize),
    OtherPass,
    SeekPre,
    LoopPost,
    RestartPost,
    LatencyChange,
    OwnerChange,
    RejectedBlock,
    Periodic,
}

#[derive(Debug)]
struct Callback {
    raw: i64,
    render: Option<i64>,
    latency: PresentationLatencySamples,
    wall: usize,
    epoch: u64,
    owner: u64,
    accepted: bool,
    // Test oracle only: physical FIFO provenance, not clock evidence and never given to a reader.
    source_start: i64,
    audio: Vec<f64>,
}

struct Side {
    meter: MeterSession,
    tracker: Arc<RecordTakeTracker>,
    frames: u64,
    callbacks: Vec<Callback>,
}

impl Side {
    fn new(epoch: u64) -> Self {
        Self {
            meter: MeterSession::new_in_epoch(RATE, ChannelLayout::mono(), epoch).unwrap(),
            tracker: new_record_take_tracker(),
            frames: 0,
            callbacks: Vec::new(),
        }
    }

    fn feed(&mut self, callback: Callback, forced_epoch: bool) {
        let auxiliary = callback
            .render
            .map_or_else(AuxiliaryClockSamples::default, |raw| {
                AuxiliaryClockSamples {
                    source: AuxiliaryClockSource::AudioUnitRender,
                    samples: Some(raw),
                }
            });
        if self.callbacks.is_empty() || forced_epoch {
            self.tracker.note_transport_start(callback.raw);
        }
        let frames = callback.audio.len() as u64;
        self.tracker.note_capture_window_with_clocks_boundary(
            true,
            callback.raw,
            frames,
            CaptureClockSource::ProjectTimeline,
            callback.latency,
            auxiliary,
            forced_epoch,
        );
        if callback.accepted {
            let full_start = callback.wall as u64;
            let point = self
                .tracker
                .clock_point_for_captured_frame(full_start + 1)
                .unwrap();
            assert!(self.meter.push_active_at(
                &callback.audio,
                MeterClockStart {
                    playback_start: self.tracker.transport_start_before(full_start).and_then(
                        |raw| crate::record_take::wav_presentation_position_samples(
                            raw,
                            callback.latency.output,
                        ),
                    ),
                    position_samples: Some(point.position_samples - 1),
                    epoch: Some(point.epoch),
                    source: point.source,
                    auxiliary,
                    presentation_latency: point.presentation_latency,
                    ..MeterClockStart::default()
                },
            ));
            self.frames += frames;
        }
        self.callbacks.push(callback);
    }
}

type Four = [Option<f64>; 4];

struct Chain {
    pre: Side,
    post: Side,
    time: TimeComparisonState,
    history: MeterHistory,
}

impl Chain {
    fn new() -> Self {
        Self {
            pre: Side::new(1),
            post: Side::new(2),
            time: TimeComparisonState::default(),
            history: MeterHistory::new(),
        }
    }

    fn ingest(&mut self) {
        let pre = TimePublication {
            span: self.pre.meter.time_source_span(),
            points: self
                .pre
                .meter
                .time_raw_tail(32)
                .into_iter()
                .map(|p| p.wire)
                .collect(),
        };
        self.time.ingest(
            Some(&pre),
            &self.post.meter.time_raw_tail(64),
            &mut self.history,
        );
    }

    // Binding point: call the real, independent LEVEL-only reader here and pass
    // callback/accepted data through its production ingress. Do not give it test-oracle
    // source_start or broaden TimeComparisonState to make these tests pass.
    // At the pinned baseline, LEVEL has only the legacy TIME candidate. This is its baseline
    // *candidate* observation, not a substitute for the FFI authority/freshness check.
    fn level_delta(&self) -> Four {
        self.time.point.as_ref().map_or([None; 4], |p| {
            [
                p.wire.values[0],
                p.wire.values[1],
                p.wire.values[2],
                p.wire.crest,
            ]
        })
    }
}

fn source(n: i64, periodic: bool) -> f64 {
    if n < i64::from(RATE) {
        return 0.0;
    }
    let wave = (std::f64::consts::TAU * (n % 64) as f64 / 64.0).sin();
    if periodic {
        return 0.12 * wave;
    }
    let x = (n as u64).wrapping_mul(0x9e3779b97f4a7c15);
    let jitter = f64::from(((x ^ (x >> 29)) >> 48) as u16) / 65535.0 - 0.5;
    let level = 0.025 + 0.15 * ((n / 2053) % 53) as f64 / 52.0;
    level * (wave + 0.4 * jitter)
}

fn reported(output: u32) -> PresentationLatencySamples {
    PresentationLatencySamples {
        source: PresentationLatencySource::AudioUnitV2,
        input: None,
        output: Some(output),
    }
}

fn run(host: Host, block: usize, delay: usize, edge: Edge) -> Chain {
    let mut chain = Chain::new();
    let extra = if let Edge::ExtraPcmDelay(extra) = edge {
        extra
    } else {
        0
    };
    let physical_delay = delay + extra;
    let mut fifo = VecDeque::from(vec![0.0; physical_delay]);
    let blocks = (5 * RATE as usize).div_ceil(block);
    let pivot = blocks - 8;
    let periodic = matches!(edge, Edge::Periodic);
    for packet in 0..blocks {
        let wall = packet * block;
        let n = wall as i64;
        let changed = packet >= pivot;
        let delay_now = if changed && matches!(edge, Edge::LatencyChange) {
            2400
        } else {
            delay
        };
        if packet == pivot && matches!(edge, Edge::LatencyChange) {
            let added = delay_now.checked_sub(delay).unwrap();
            fifo.extend((n - delay_now as i64..n - delay as i64).map(|i| source(i, periodic)));
            fifo.rotate_right(added);
        }
        let fifo_delay = delay_now + extra;
        let mut pre = Callback {
            raw: n,
            render: None,
            latency: PresentationLatencySamples::default(),
            wall,
            epoch: 1,
            owner: 1,
            accepted: packet != 0,
            source_start: n,
            audio: Vec::with_capacity(block),
        };
        let mut post = Callback {
            raw: n - delay_now as i64,
            render: None,
            latency: PresentationLatencySamples::default(),
            wall,
            epoch: 1,
            owner: 1,
            accepted: packet > 1,
            source_start: n - fifo_delay as i64,
            audio: Vec::with_capacity(block),
        };
        if matches!(host, Host::Logic) {
            pre.latency = reported(delay_now as u32 + 128);
            post.latency = reported(128);
            pre.raw += i64::from(delay_now as u32 + 128);
            // One extra sample in the second callback; later callback positions continue from it.
            if packet == 0 {
                pre.raw -= 1;
            }
            post.raw += 128;
            pre.render = Some(n);
            post.render = Some(n + i64::from(matches!(edge, Edge::RenderMismatch)));
        }
        if let Edge::UnreportedOffset(offset) = edge {
            post.raw += offset as i64;
        }
        if changed {
            match edge {
                Edge::OtherPass => post.epoch = 2, // repeated project coordinates, other traversal
                Edge::SeekPre => {
                    pre.epoch = 2;
                    pre.raw += 48_000;
                }
                Edge::LoopPost => {
                    post.epoch = 2;
                    post.raw -= 96_000;
                }
                Edge::RestartPost => post.epoch = 2,
                Edge::OwnerChange => post.owner = 2,
                _ => {}
            }
        }
        if packet == pivot && matches!(edge, Edge::RejectedBlock | Edge::RestartPost) {
            post.accepted = false;
        }
        for i in n..n + block as i64 {
            let sample = source(i, periodic);
            fifo.push_back(sample);
            pre.audio.push(sample);
            post.audio.push(0.5 * fifo.pop_front().unwrap());
        }
        let pre_epoch = chain
            .pre
            .callbacks
            .last()
            .is_some_and(|old| old.epoch != pre.epoch);
        let post_epoch = chain
            .post
            .callbacks
            .last()
            .is_some_and(|old| old.epoch != post.epoch);
        if packet == pivot && matches!(edge, Edge::OwnerChange) {
            chain.post.meter.retire_time_worker_span();
        }
        chain.pre.feed(pre, pre_epoch);
        chain.post.feed(post, post_epoch);
        chain.ingest();
        if wall + block <= RATE as usize {
            assert_eq!(
                chain.level_delta(),
                [None; 4],
                "silent head supplied a delta"
            );
        }
        if changed
            && matches!(
                edge,
                Edge::OtherPass
                    | Edge::SeekPre
                    | Edge::LoopPost
                    | Edge::RestartPost
                    | Edge::LatencyChange
                    | Edge::OwnerChange
                    | Edge::RejectedBlock
            )
        {
            assert_eq!(
                chain.level_delta(),
                [None; 4],
                "held point survived edge at {wall}"
            );
        }
    }
    // Both meter producers genuinely admitted a full non-silent run before the edge. Probing
    // only empty fixtures would falsely pass every rejection below.
    assert!(chain.pre.frames > MIN_LONG_FRAMES && chain.post.frames > MIN_LONG_FRAMES);
    assert!(chain.pre.meter.snapshot().summary.lufs_i.is_some());
    assert!(chain.post.meter.snapshot().summary.lufs_i.is_some());
    assert_ne!(
        chain.pre.callbacks.iter().find(|b| b.accepted).unwrap().raw,
        chain
            .post
            .callbacks
            .iter()
            .find(|b| b.accepted)
            .unwrap()
            .raw,
    );
    chain
}

fn expect_half_gain(chain: &Chain) {
    // Check known FIFO output against paired source indices, independently of the observed
    // clock. These assertions are setup guards, not the test's independent production verdict.
    let last = chain.post.callbacks.last().unwrap();
    let common_end = (last.source_start + last.audio.len() as i64).div_euclid(4800) * 4800;
    let start = common_end - MIN_LONG_FRAMES as i64;
    assert!(start >= i64::from(RATE));
    let mut checked = 0;
    for block in chain.post.callbacks.iter().filter(|b| b.accepted) {
        for (i, sample) in block.audio.iter().copied().enumerate() {
            let n = block.source_start + i as i64;
            if (start..common_end).contains(&n) {
                assert_eq!(sample.to_bits(), (0.5 * source(n, false)).to_bits());
                checked += 1;
            }
        }
    }
    assert_eq!(checked, MIN_LONG_FRAMES);
    let expected = 20.0 * 0.5_f64.log10();
    for (name, actual, want) in [
        ("M", chain.level_delta()[0], expected),
        ("S", chain.level_delta()[1], expected),
        ("TP", chain.level_delta()[2], expected),
        ("CREST", chain.level_delta()[3], 0.0),
    ] {
        let actual =
            actual.unwrap_or_else(|| panic!("W5 {name}: expected admitted LEVEL delta; got —"));
        assert!(
            (actual - want).abs() < TOLERANCE_DB,
            "W5 {name}: {actual} vs {want}"
        );
    }
    assert!(
        chain.time.point.is_none(),
        "LEVEL must not seed the legacy TIME/Record/Reference point"
    );
}

#[test]
#[ignore = "K22-W5 段6で製品の LEVEL reader に接続したら通常試験へ戻す"]
fn reaper_positive_requires_real_level_only_reader() {
    for delay in [480, 2400] {
        expect_half_gain(&run(Host::Reaper, 512, delay, Edge::Stable));
    }
}

#[test]
#[ignore = "requires the independent LEVEL-only reader"]
fn logic_positive_requires_real_level_only_reader() {
    for delay in [480, 2400] {
        for block in [512, 1024] {
            expect_half_gain(&run(Host::Logic, block, delay, Edge::Stable));
        }
    }
}

#[test]
fn same_host_clocks_with_extra_pcm_delay_and_inconsistent_render_stay_empty() {
    for host in [Host::Reaper, Host::Logic] {
        let good = run(host, 512, 480, Edge::Stable);
        let bad = run(host, 512, 480, Edge::ExtraPcmDelay(1));
        for (a, b) in good.post.callbacks.iter().zip(&bad.post.callbacks) {
            assert_eq!((a.raw, a.render, a.latency), (b.raw, b.render, b.latency));
            assert_eq!(a.source_start, b.source_start + 1);
        }
        assert_ne!(
            good.post.callbacks.last().unwrap().audio,
            bad.post.callbacks.last().unwrap().audio
        );
        assert_eq!(bad.level_delta(), [None; 4]);
    }
    assert_eq!(
        run(Host::Logic, 1024, 2400, Edge::RenderMismatch).level_delta(),
        [None; 4]
    );
}

#[test]
fn unproved_offsets_and_periodic_ambiguity_stay_empty() {
    for offset in [1, 4096, 4800] {
        assert_eq!(
            run(Host::Reaper, 512, 480, Edge::UnreportedOffset(offset)).level_delta(),
            [None; 4]
        );
    }
    assert_eq!(
        run(Host::Logic, 512, 480, Edge::Periodic).level_delta(),
        [None; 4]
    );
}

#[test]
fn a_different_pass_seek_wrap_stop_latency_owner_or_missing_ingest_retires_the_point() {
    for edge in [
        Edge::OtherPass,
        Edge::SeekPre,
        Edge::LoopPost,
        Edge::RestartPost,
        Edge::LatencyChange,
        Edge::OwnerChange,
        Edge::RejectedBlock,
    ] {
        let chain = run(Host::Reaper, 512, 480, edge);
        if matches!(edge, Edge::OwnerChange) {
            assert_ne!(
                chain.post.callbacks.first().unwrap().owner,
                chain.post.callbacks.last().unwrap().owner,
            );
        }
        assert_eq!(chain.level_delta(), [None; 4]);
    }
}

#[test]
fn baseline_level_probe_keeps_legacy_pair_and_measured_summary_separate() {
    let chain = run(Host::Reaper, 512, 480, Edge::Stable);
    let values = || {
        let s = chain.post.meter.snapshot();
        [
            s.current.lufs_m,
            s.current.lufs_s,
            s.current.true_peak,
            s.current.crest,
        ]
        .map(|x| x.map(f64::to_bits))
    };
    let before = values();
    assert!(before.into_iter().all(|value| value.is_some()));
    let _ = chain.level_delta();
    assert_eq!(values(), before);
    assert!(chain.time.point.is_none());
    assert!(chain
        .history
        .recent(MeterHistoryResolution::Hz10, 64)
        .iter()
        .all(|p| {
            p.lufs_m.mean.is_none() && p.lufs_s.mean.is_none() && p.true_peak.mean.is_none()
        }));
}

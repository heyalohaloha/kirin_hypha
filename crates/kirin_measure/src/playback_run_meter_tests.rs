use super::*;
use crate::channel_layout::ChannelLayout;

fn meter() -> PlaybackRunMeter {
    PlaybackRunMeter::new(7, 2, ChannelLayout::mono())
}

fn signal(n: usize, rate: u32, amp: f64) -> Vec<f64> {
    (0..n)
        .map(|i| amp * (i as f64 * std::f64::consts::TAU * 997.0 / rate as f64).sin())
        .collect()
}

fn edge(offset: usize, change: Change) -> Edge {
    Edge { offset, change }
}

fn start(rate: u32) -> Change {
    Change::Start(rate)
}

#[test]
fn stop_and_restart_in_one_chunk() {
    let mut m = meter();
    let mut samples = signal(24_000, 48_000, 0.8);
    samples.extend(vec![1.0; 8]);
    samples.extend(signal(24_000, 48_000, 0.08));
    let mut r = Vec::new();
    m.consume(
        100,
        &samples,
        &[
            edge(0, start(48_000)),
            edge(24_000, Change::Stop),
            edge(24_008, start(48_000)),
            edge(48_008, Change::Stop),
        ],
        |s| r.push(s),
    )
    .unwrap();
    assert_eq!((r[0].begin, r[0].end), (100, 24_100));
    assert_eq!((r[1].begin, r[1].end), (24_108, 48_108));
    assert_eq!(
        r[0].id,
        RunId {
            source: 7,
            epoch: 2,
            seq: 1
        }
    );
    assert_eq!(r[1].id.seq, 2);
    assert!(r[0].true_peak.unwrap() - r[1].true_peak.unwrap() > 19.9);
    assert!(r[0].integrated.unwrap() - r[1].integrated.unwrap() > 19.9);
}

#[test]
fn seek_and_loop_close_distinct_runs() {
    let mut m = meter();
    let mut r = Vec::new();
    m.consume(
        0,
        &[0.1; 12],
        &[
            edge(0, start(48_000)),
            edge(4, Change::Seek),
            edge(8, Change::Loop),
            edge(12, Change::Stop),
        ],
        |s| r.push(s),
    )
    .unwrap();
    assert_eq!(
        r.iter()
            .map(|s| (s.id.seq, s.begin, s.end))
            .collect::<Vec<_>>(),
        [(1, 0, 4), (2, 4, 8), (3, 8, 12)]
    );
}

#[test]
fn frames_and_events_missing_are_not_silence() {
    let mut m = meter();
    let mut r = Vec::new();
    m.consume(
        0,
        &signal(24_000, 48_000, 0.5),
        &[edge(0, start(48_000))],
        |_| panic!(),
    )
    .unwrap();
    m.consume(
        24_002,
        &[0.1; 5],
        &[
            edge(3, Change::Stop),
            edge(3, start(48_000)),
            edge(4, Change::Missing),
            edge(5, Change::Stop),
        ],
        |s| r.push(s),
    )
    .unwrap();
    assert_eq!(r.len(), 2);
    for s in r {
        assert!(s.incomplete);
        assert_eq!(s.integrated, None);
        assert_eq!(s.true_peak, None);
        assert_eq!(s.lra, None);
    }
}

#[test]
fn silence_and_short_have_different_reasons() {
    let mut m = meter();
    let mut r = Vec::new();
    m.consume(
        0,
        &[0.0; 24_100],
        &[
            edge(0, start(48_000)),
            edge(24_000, Change::Stop),
            edge(24_000, start(48_000)),
            edge(24_100, Change::Stop),
        ],
        |s| r.push(s),
    )
    .unwrap();
    assert_eq!(
        r[0].integrated_reason,
        Some(Unavailable::SilenceOrBelowGate)
    );
    assert_eq!(r[1].integrated_reason, Some(Unavailable::TooShort));
    assert_eq!(r[0].audible_frames, None);
    assert_eq!(r[0].lra_reason, Some(Unavailable::TooShort));
    assert!(!r[0].incomplete);
}

#[test]
fn rate_cutover_flushes_44100_tail_without_bleeding_into_48000() {
    let mut m = meter();
    let mut r = Vec::new();
    let mut a = signal(24_007, 44_100, 0.6);
    a.extend(vec![0.0; 24_003]);
    m.consume(
        0,
        &a,
        &[
            edge(0, start(44_100)),
            edge(24_007, Change::Rate(48_000)),
            edge(48_010, Change::Stop),
        ],
        |s| r.push(s),
    )
    .unwrap();
    assert_eq!((r[0].end, r[1].begin), (24_007, 24_007));
    assert_eq!((r[0].sample_rate, r[1].sample_rate), (44_100, 48_000));
    assert_eq!(r[0].measured_frames, (24_007_u64 * 48_000).div_ceil(44_100));
    assert!(r[0].true_peak.is_some());
    assert_eq!(r[1].true_peak, None);
}

#[test]
fn different_buffer_partitions_produce_identical_metrics() {
    for rate in [44_100, 48_000] {
        let measure = |chunk: usize| {
            let mut m = meter();
            let mut out = Vec::new();
            let a = signal(rate as usize * 4 + 13, rate, 0.3);
            for (i, b) in a.chunks(chunk).enumerate() {
                let at = i * chunk;
                let mut edges = Vec::new();
                if at == 0 {
                    edges.push(edge(0, start(rate)));
                }
                if at + b.len() == a.len() {
                    edges.push(edge(b.len(), Change::Stop));
                }
                m.consume(at as u64, b, &edges, |s| out.push(s)).unwrap();
            }
            out
        };
        let a = measure(1024);
        let b = measure(389);
        assert!(a[0].integrated.is_some());
        assert!(a[0].lra.is_some());
        assert_eq!(a, b);
    }
}

#[test]
fn rejects_replay_and_bad_edges_without_moving_cursor() {
    let mut m = meter();
    m.consume(0, &[0.1; 8], &[edge(0, start(48_000))], |_| panic!())
        .unwrap();
    assert!(m.consume(7, &[0.1; 2], &[], |_| panic!()).is_err());
    assert!(m
        .consume(
            8,
            &[0.1; 2],
            &[edge(2, Change::Stop), edge(1, Change::Seek)],
            |_| panic!()
        )
        .is_err());
    m.consume(8, &[0.1; 2], &[edge(2, Change::Stop)], |s| {
        assert_eq!(s.end, 10)
    })
    .unwrap();
}

#[test]
fn unsupported_rate_is_absent_not_a_silent_measurement() {
    let mut m = meter();
    let mut r = Vec::new();
    m.consume(
        0,
        &[0.0; 31],
        &[edge(0, start(0)), edge(31, Change::Stop)],
        |s| r.push(s),
    )
    .unwrap();
    assert_eq!(r[0].integrated_reason, Some(Unavailable::Unsupported));
    assert_eq!(r[0].true_peak, None);
    assert!(r[0].incomplete);
}

#[test]
fn a_short_above_gate_burst_does_not_create_a_three_second_range() {
    let mut m = meter();
    let mut samples = signal(19_200, 48_000, 0.0006);
    samples.resize(192_000, 0.0);
    let mut results = Vec::new();
    m.consume(
        0,
        &samples,
        &[edge(0, start(48_000)), edge(192_000, Change::Stop)],
        |s| results.push(s),
    )
    .unwrap();
    assert_eq!(results.len(), 1);
    assert!(
        results[0].integrated.is_some(),
        "400-ms burst passed I gate"
    );
    assert_eq!(results[0].lra, None, "no 3-s block passed LRA gate");
    assert_eq!(results[0].lra_reason, Some(Unavailable::SilenceOrBelowGate));
}

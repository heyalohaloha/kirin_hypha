//! A1 (B17): the timing evidence travels in exchange schema 10 and changes no measured value.
use super::*;
use crate::channel_layout::ChannelLayout;
use crate::{MeterClockStart, MeterSession};

fn session(epoch: u64, gain: f64) -> Arc<Mutex<MeterSession>> {
    let mut session = MeterSession::new_in_epoch(48_000, ChannelLayout::stereo(), epoch).unwrap();
    let samples: Vec<f64> = (0..96_000_usize)
        .flat_map(|frame| {
            let level = 0.03 + 0.15 * ((frame / 2053) % 7) as f64 / 6.0;
            let value =
                gain * level * (frame as f64 * std::f64::consts::TAU * 997.0 / 48_000.0).sin();
            [value, value]
        })
        .collect();
    assert!(session.push_active_at(
        &samples,
        MeterClockStart {
            position_samples: Some(0),
            epoch: Some(1),
            source: CaptureClockSource::ProjectTimeline,
            presentation_latency: crate::PresentationLatencySamples {
                source: crate::PresentationLatencySource::Vst3,
                input: Some(0),
                output: Some(0),
            },
            ..Default::default()
        },
    ));
    Arc::new(Mutex::new(session))
}

fn joined(strip_timing: bool) -> (Vec<[Option<u64>; 7]>, Vec<MeterHistoryEntry>) {
    let pre = session(1, 1.0);
    let post = session(2, 0.5);
    let strip = |mut wire: TimeWirePoint| {
        assert!(wire.timing.levels().is_some());
        if strip_timing {
            wire.timing = Default::default();
        }
        wire
    };
    let remote = pre.lock().unwrap().time_raw_tail(64);
    let local = post.lock().unwrap().time_raw_tail(64);
    let mut state = TimeComparisonState::default();
    let mut history = MeterHistory::new();
    let mut current = Vec::new();
    for end in 1..=remote.len() {
        let publication = TimePublication {
            span: remote[0].wire.span,
            points: remote[..end].iter().map(|p| strip(p.wire)).collect(),
        };
        let local: Vec<_> = local[..end]
            .iter()
            .map(|p| TimeRawPoint {
                wire: strip(p.wire),
                completed: p.completed,
            })
            .collect();
        state.ingest(Some(&publication), &local, &mut history);
        let point = state.point.as_ref().map(|p| p.wire);
        current.push(std::array::from_fn(|i| {
            point
                .and_then(|p| if i < 6 { p.values[i] } else { p.crest })
                .map(f64::to_bits)
        }));
    }
    (current, history.recent(MeterHistoryResolution::Hz10, 64))
}

#[test]
fn timing_evidence_does_not_change_one_bit_of_an_undelayed_comparison() {
    let (with, with_history) = joined(false);
    let (without, without_history) = joined(true);
    assert_eq!(with, without);
    assert_eq!(with_history, without_history);
    assert!(with.iter().filter(|values| values[0].is_some()).count() >= 10);
    let expected = 20.0 * 0.5_f64.log10();
    let last = with.last().unwrap();
    for metric in [0, 2] {
        assert!((f64::from_bits(last[metric].unwrap()) - expected).abs() < 0.03);
    }
}

#[test]
fn a_schema_nine_peer_is_incompatible_and_creates_no_delta() {
    let directory = tempfile::tempdir().unwrap();
    let pre = MeterDeltaHistoryExchange::new(48_000, session(1, 1.0));
    pre.service_pre_endpoint("pre", "song", "owner", directory.path())
        .unwrap();
    let pre_json = directory.path().join("pre.json");
    fs::write(
        &pre_json,
        br#"{"instance_id":"pre","daw_session_id":"song","watch_owner_id":"owner","signal_state":"active"}"#,
    )
    .unwrap();
    let target = || crate::meter_delta_history::chain_exchange_tests::bound_target(&pre_json);
    let exchange_file = directory.path().join(METER_HISTORY_EXCHANGE_FILE);
    let mut wire: serde_json::Value =
        serde_json::from_slice(&fs::read(&exchange_file).unwrap()).unwrap();
    assert_eq!(wire["schema"], 10);
    assert_eq!(METER_HISTORY_EXCHANGE_SCHEMA, 10);
    assert!(wire["time"]["points"]
        .as_array()
        .unwrap()
        .iter()
        .all(|point| point["timing"]["level"]
            .as_str()
            .is_some_and(|level| level.len() == 40)));

    let current = MeterDeltaHistoryExchange::new(48_000, session(2, 0.5));
    current.service_post_endpoint(target());
    assert!(!current.recent(MeterHistoryResolution::Hz10, 64).is_empty());

    // The same facts from a build that predates the timing evidence: rejected as a unit.
    wire["schema"] = 9.into();
    for point in wire["time"]["points"].as_array_mut().unwrap() {
        point.as_object_mut().unwrap().remove("timing");
    }
    fs::write(&exchange_file, serde_json::to_vec(&wire).unwrap()).unwrap();
    let old_peer = MeterDeltaHistoryExchange::new(48_000, session(2, 0.5));
    old_peer.service_post_endpoint(target());
    assert!(old_peer.recent(MeterHistoryResolution::Hz10, 64).is_empty());
    let delta = old_peer.delta.lock().unwrap();
    assert_eq!(delta.time.reason, TimeComparisonReason::Incompatible);
    assert!(delta.time.point.is_none());
}

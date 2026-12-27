use super::*;
use crate::channel_layout::ChannelLayout;
use crate::watch_playback_pass::w5::meter_window::{W5ActiveSpan, W5MeterIdentity};
use crate::{CaptureClockSource, MeterClockStart};

const RATE: u32 = 48_000;
const STEP: i64 = 4_800;
const START: i64 = 48_000;
const TICKET: u64 = 1 << 32;

fn clock(position: i64, begin: i64) -> MeterClockStart {
    MeterClockStart {
        position_samples: Some(position),
        playback_start: Some(begin),
        epoch: Some(1),
        source: CaptureClockSource::ProjectTimeline,
        ..MeterClockStart::default()
    }
}

fn feed(pre: &mut MeterSession, post: &mut MeterSession, binding: W5Binding) {
    // Positive old-clock negative: PRE and POST started and were first observed at different
    // places. Neither role claims presentation latency, so the old TIME clock cannot be used.
    assert!(pre.push_active_at(&[0.125; 960], clock(START - 480, START - 480)));
    for block in 0_i64..32 {
        let start = START + block * STEP;
        let base: Vec<f64> = (start..start + STEP)
            .flat_map(|frame| {
                let phase = frame as f64 / f64::from(RATE);
                let sample = (phase * 700.0).sin() * (0.14 + 0.05 * (phase * 12.0).cos());
                [sample, -sample]
            })
            .collect();
        let half: Vec<f64> = base.iter().map(|value| 0.5 * value).collect();
        for (meter, audio, initial, selected_post) in [
            (&mut *pre, base.as_slice(), START - 480, None),
            (&mut *post, half.as_slice(), START, Some((binding, TICKET))),
        ] {
            assert!(meter.push_active_at_with_w5(
                audio,
                clock(start, initial),
                |tracker, count| {
                    tracker.accept_active(
                        count,
                        Some(W5ActiveSpan {
                            identity: W5MeterIdentity {
                                pre_owner: binding.pre_owner,
                                pre_run: 4,
                                pre_pdc_generation: 0,
                                post_pdc_generation: 0,
                                selected_post,
                                local_ring: 1,
                                local_capture_epoch: 1,
                                local_run: 2,
                                local_clock_revision: 1,
                                local_format_generation: 1,
                                rate: RATE,
                                channels: 2,
                            },
                            project_start: start,
                            pre_processing_start: start + 480,
                        }),
                    );
                }
            ));
        }
    }
}

#[test]
fn w5_level_reader_io_preserves_legacy_publication_and_current_selection_only() {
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
    let claimed = 1.0_f64;
    let binding = W5Binding {
        host_incarnation: [1, 2],
        post_owner: [3, 4],
        pre_owner: [5, 6],
        binding_revision: 3,
        claim: claimed.to_bits(),
        rate: RATE,
        channels: 2,
        pre_floor: 1,
    };
    feed(&mut pre.lock().unwrap(), &mut post.lock().unwrap(), binding);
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
        .with_post_binding(
            &uuid::Uuid::from_u64_pair(3, 4).to_string(),
            "post",
            3,
            claimed,
        )
        .unwrap();
    pre_io
        .service_pre_endpoint("p", "d", "o", temp.path())
        .unwrap();
    post_io.service_post_endpoint(Some(target.clone()));
    let delta = post_io
        .w5_level_delta(&binding, TICKET, Instant::now())
        .unwrap();
    assert!((delta.values[0].unwrap() + 6.0206).abs() < 0.15);
    assert!((delta.values[1].unwrap() + 6.0206).abs() < 0.15);
    assert!((delta.values[2].unwrap() + 6.0206).abs() < 0.15);
    assert!(delta.values[3].unwrap().abs() < 0.15);
    assert!(post_io
        .w5_level_delta(&binding, TICKET + 1, Instant::now())
        .is_none());
    let original = fs::read(temp.path().join(METER_HISTORY_EXCHANGE_FILE)).unwrap();
    assert!(serde_json::from_slice::<serde_json::Value>(&original)
        .unwrap()
        .get("w5_level_history")
        .is_none());
    fs::write(temp.path().join(FILE), b"not a valid optional W5 sidecar").unwrap();
    post_io.service_post_endpoint(Some(target));
    assert!(post_io
        .w5_level_delta(&binding, TICKET, Instant::now())
        .is_none());
    assert_eq!(
        fs::read(temp.path().join(METER_HISTORY_EXCHANGE_FILE)).unwrap(),
        original
    );
}

#[path = "w5_level_linear_exchange_tests.rs"]
mod linear;

#[test]
fn w5_writer_hands_every_value_at_once_and_the_file_keeps_the_same_bytes() {
    use crate::watch_snapshot_lease::watch_bus::peer;
    let temp = tempfile::tempdir().unwrap();
    let envelope = |owner: &str| Envelope {
        schema: SCHEMA,
        pre_instance: "p".into(),
        watch_owner: owner.into(),
        daw_session: "d".into(),
        points: Vec::new(),
    };
    let dir = temp
        .path()
        .join(uuid::Uuid::from_u64_pair(1, 1).to_string())
        .join(uuid::Uuid::from_u64_pair(2, 2).to_string());
    fs::create_dir_all(&dir).unwrap();
    let path = dir.join(FILE);
    let mut writer = Writer::default();
    for owner in ["first", "second"] {
        writer.write(&dir, Some(envelope(owner)));
        let handed = peer::read(&path, Kind::Levels).unwrap();
        assert_eq!(handed, serde_json::to_vec(&envelope(owner)).unwrap());
    }
    std::thread::sleep(std::time::Duration::from_millis(1100));
    writer.write(&dir, None);
    assert_eq!(
        fs::read(&path).unwrap(),
        serde_json::to_vec(&envelope("second")).unwrap()
    );

    // Folders without the two identities have no slot: the file carries it, and only a plain
    // file (or nothing) is replaced.
    let plain = temp.path().join("plain");
    fs::create_dir_all(plain.join(FILE)).unwrap();
    let mut writer = Writer::default();
    writer.write(&plain, Some(envelope("first")));
    assert!(plain.join(FILE).is_dir());
    fs::remove_dir(plain.join(FILE)).unwrap();
    writer.write(&plain, Some(envelope("first")));
    assert_eq!(
        fs::read(plain.join(FILE)).unwrap(),
        serde_json::to_vec(&envelope("first")).unwrap()
    );
    fs::remove_file(plain.join(FILE)).unwrap();
    writer.write(&plain, Some(envelope("first")));
    assert!(plain.join(FILE).is_file(), "a removed file comes back");
}

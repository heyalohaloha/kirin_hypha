use super::super::{
    LocalWatchDisplay, Measurement, WatchMetadata, WatchView, Writer, FACETS, MAX_WATCH_BYTES,
};
use super::*;
use crate::channel_layout::ChannelLayout;
use crate::meter_session::{MeterSession, MeterSessionState, WatchRead};
use crate::SignalState;
use serde::Deserialize;
use serde_json::{json, Value};
use std::path::Path;
use std::sync::Arc;

const BASE: &str = r#"{"v":2,"role":"POST","crest":2.3}"#;
const OWNER: &str = "synthetic-mix-owner";

fn fixture() -> MeterSessionSnapshot {
    let mut meter = MeterSession::new(48_000, ChannelLayout::stereo())
        .unwrap()
        .snapshot();
    meter.state = MeterSessionState::Active;
    meter.active_frames = 14_400;
    meter.observed_frames = 14_400;
    meter.current.computed = true;
    meter.stereo.vu_dbfs[0] = Some(-11.0);
    meter.stereo.vu_dbfs[1] = Some(-19.0);
    meter.summary.lufs_i = Some(-15.254);
    meter.summary.lra = Some(f64::NAN);
    meter.summary.max_true_peak = Some(-1.019);
    meter.max_lufs_m = Some(f64::INFINITY);
    meter.plr = Some(14.2351);
    meter.song_psr = Some(6.0);
    meter.stereo.clip_events[..2].copy_from_slice(&[3, 5]);
    meter.stereo.balance_db = Some(2.345);
    meter.stereo.balance_state = BalanceState::Numeric;
    meter.stereo.correlation = Some(0.792);
    meter.stereo.field_observation_count = 30;
    meter.stereo.field_density[0] = 255;
    meter.stereo.mono_sum_db[0] = Some(-3.18);
    meter.stereo.mono_sum_db[1] = Some(f32::INFINITY);
    meter.stereo.mono_sum_approximate_below_hz = 30.0;
    meter
}

fn publication() -> (Arc<MeterSessionPublication>, MeterSessionSnapshot) {
    let snapshot = fixture();
    let initial = MeterSession::new(48_000, ChannelLayout::stereo())
        .unwrap()
        .snapshot();
    let source = Arc::new(MeterSessionPublication::new(initial));
    source.publish_meter_feed(snapshot.clone(), true);
    (source, snapshot)
}

fn observation(publication: &MeterSessionPublication) -> WatchObservation {
    let WatchRead::Known(observation) = publication.try_watch_observation() else {
        panic!("synthetic complete realtime observation missing");
    };
    observation
}

fn decode(wire: String) -> Value {
    serde_json::from_str(&wire).unwrap()
}

fn frame(cached: &Cached) -> Frame<'_> {
    Frame {
        playback_passes: None,
        mix_display: Some(cached),
        name: None,
        measurement: Some(Measurement::TwoMix),
        channels: 2,
        sampled_at_ms: None,
        levels: None,
        surround_5_1: None,
        opened: Some(13),
        touched: Some(29),
        view: WatchView::from_codes(1, 1, 1, 0).map(|value| (value, super::super::Cause::User)),
        blind: false,
    }
}

#[test]
fn watch_mix_display_scope_normal_post_under_blind_and_no_stale_when_busy() {
    let (source, snapshot) = publication();
    let metadata = Arc::new(WatchMetadata::default());
    let tracker = Arc::new(crate::record_take::RecordTakeTracker::default());
    let display = LocalWatchDisplay::new(Some(source.clone()), metadata.clone(), 2)
        .with_capture_tracker(tracker.clone());
    let path = Path::new("synthetic/2mix.json");
    let post = |signal| decode(display.extend_post(BASE.into(), signal, path, OWNER));
    metadata.set_measurement(Some(Measurement::Track));
    assert!(post(SignalState::Active).get("mix_display").is_none());
    metadata.set_measurement(Some(Measurement::TwoMix));
    // A forged legacy role does not supply POST authority.
    assert!(
        decode(display.extend(BASE.into(), SignalState::Active, path, OWNER))
            .get("mix_display")
            .is_none()
    );
    metadata.set_link_window(
        Some(13),
        None,
        WatchView::from_codes(1, 1, 1, 0),
        super::super::Cause::Host,
        true,
    );
    let on = post(SignalState::Active);
    assert_eq!(on["link"]["hold"], "blind");
    assert!(on.get("view").is_none());
    assert_eq!(on["mix_display"]["level"]["lufs_i"], -15.25);
    assert!(on["mix_display"].get("track_name").is_none());
    source.while_watch_busy_for_test(|| {
        let blocked = post(SignalState::Active);
        assert!(blocked.get("mix_display").is_none());
        assert!(
            blocked["meter_display"]["vu_dbfs_300ms"].is_array(),
            "legacy meter still has its old documented reuse"
        );
    });
    assert!(
        post(SignalState::Active).get("mix_display").is_none(),
        "recovery must not bypass 5 Hz or restore stale bytes"
    );
    for quiet in [SignalState::Inactive, SignalState::Bypassed] {
        assert!(post(quiet).get("mix_display").is_none());
    }
    tracker.note_block(crate::record_take::RecordTakeBlock {
        generation: 0,
        recording: false,
        rendered: false,
        playing: true,
        offline: true,
        position_valid: false,
        position_samples: 0,
        num_frames: 1,
        clock_start_samples: 0,
        clock_end_samples: None,
    });
    assert!(post(SignalState::Active).get("mix_display").is_none());
    // Even without the capture guard, a completed 300-ms window of actual silence is absent.
    let mut silent = snapshot;
    silent.stereo.vu_dbfs.fill(None);
    silent.observed_frames += 4_800;
    silent.active_frames += 4_800;
    source.publish_meter_feed(silent, true);
    let quiet_display = LocalWatchDisplay::new(Some(source.clone()), metadata, 2);
    assert!(
        decode(quiet_display.extend_post(BASE.into(), SignalState::Active, path, OWNER))
            .get("mix_display")
            .is_none()
    );
}

#[test]
fn watch_mix_display_projection_rounding_625_bytes_and_one_sided_state() {
    let sample = fixture();
    let projection = serde_json::to_value(Sample::from(&sample)).unwrap();
    assert_eq!(
        projection["level"],
        json!({"lufs_i":-15.25,"lra":null,"max_true_peak":-1.02,
        "max_lufs_m":null,"plr":14.24,"song_psr":6.0,"clip_events":[3,5]})
    );
    assert_eq!(projection["space"]["balance_state"], "numeric");
    assert_eq!(projection["space"]["balance_db"], 2.35);
    assert_eq!(projection["space"]["correlation"], 0.79);
    assert_eq!(projection["space"]["field_size"], 25);
    assert_eq!(projection["space"]["field_observations"], 30);
    let density = projection["space"]["field"].as_str().unwrap();
    assert_eq!(density, format!("/wAA{}AA==", "A".repeat(828)));
    let mono = projection["space"]["mono_sum_db"].as_array().unwrap();
    assert_eq!(mono.len(), 32);
    assert_eq!(mono[0], -3.2);
    assert!(mono[1].is_null());
    assert!(projection["spectrum"].is_null());
    for (balance_state, expected) in [
        (BalanceState::LeftOnly, "left_only"),
        (BalanceState::RightOnly, "right_only"),
        (BalanceState::Unavailable, "unavailable"),
    ] {
        let mut initial = sample.clone();
        initial.stereo.balance_state = balance_state;
        initial.stereo.field_observation_count = 0;
        initial.stereo.balance_db = Some(f64::INFINITY);
        let space = serde_json::to_value(Sample::from(&initial)).unwrap()["space"].clone();
        assert_eq!(space["balance_state"], expected);
        assert!(space["balance_db"].is_null());
        assert_eq!(space["field_observations"], 0);
        assert!(space["field"].is_null());
    }
}

#[test]
fn watch_mix_display_cadence_seq_budget_legacy_and_freshness() {
    let (source, mut snapshot) = publication();
    let t0 = Instant::now();
    let mut cache = Cache::default();
    let mut writer = Writer::default();
    let mutate = |writer: &mut Writer, cached: &Cached| {
        decode(writer.append(BASE, OWNER, &frame(cached), FACETS).unwrap())
    };
    let stored = cache.read(&source, observation(&source), 1000, t0).unwrap();
    let first = mutate(&mut writer, stored);
    let seq = first["mix_display"]["seq"].as_u64().unwrap();
    assert_eq!(seq, 1);
    let plain = Writer::default()
        .append(BASE, OWNER, &frame(stored), FACETS)
        .unwrap();
    let byte = serde_json::to_string(&first["mix_display"]).unwrap().len();
    assert!(byte <= 3072);
    let pad = "x".repeat(MAX_WATCH_BYTES - plain.len() + 64);
    let padded = format!("{},\"pad\":\"{pad}\"}}", BASE.trim_end_matches('}'));
    let wire = Writer::default()
        .append(&padded, OWNER, &frame(stored), FACETS)
        .unwrap();
    assert!(wire.len() <= MAX_WATCH_BYTES);
    let omitted = decode(wire);
    assert_eq!(omitted["link"]["omitted"], json!(["mix_display"]));
    assert!(omitted.get("focus").is_some());
    #[derive(Deserialize)]
    struct Old {
        v: u8,
        role: String,
        crest: f64,
    }
    let old: Old = serde_json::from_str(&plain).unwrap();
    assert_eq!((old.v, old.role.as_str(), old.crest), (2, "POST", 2.3));

    snapshot.active_frames += 4_800;
    snapshot.observed_frames += 4_800;
    source.publish_meter_feed(snapshot.clone(), true);
    let same = cache
        .read(
            &source,
            observation(&source),
            1100,
            t0 + Duration::from_millis(199),
        )
        .unwrap();
    assert_eq!(
        mutate(&mut writer, same)["mix_display"],
        first["mix_display"]
    );
    let same_due = cache
        .read(&source, observation(&source), 1200, t0 + PERIOD)
        .unwrap();
    let same_due = mutate(&mut writer, same_due);
    assert_eq!(same_due["mix_display"]["seq"], seq);
    assert_eq!(same_due["mix_display"]["sampled_at_ms"], 1200);

    let previous = observation(&source);
    snapshot.active_frames += 4_800;
    snapshot.observed_frames += 4_800;
    snapshot.summary.lufs_i = Some(-20.0);
    source.publish_meter_feed(snapshot.clone(), true);
    assert!(
        cache
            .read(&source, previous, 1250, t0 + Duration::from_millis(201))
            .is_none(),
        "mismatched publication must not borrow old bytes"
    );
    assert!(cache
        .read(
            &source,
            observation(&source),
            1251,
            t0 + Duration::from_millis(202)
        )
        .is_none());
    let changed = cache
        .read(&source, observation(&source), 1400, t0 + PERIOD * 2)
        .unwrap();
    let changed = mutate(&mut writer, changed);
    assert_eq!(changed["mix_display"]["seq"], seq + 1);
    assert_eq!(changed["mix_display"]["level"]["lufs_i"], -20.0);
}

#[test]
fn watch_mix_display_rejects_changed_epoch_locked_snapshot_and_uncertain_context() {
    let (source, mut sample) = publication();
    let t0 = Instant::now();
    let mut cache = Cache::default();
    let known = observation(&source);
    assert!(cache.read(&source, known, 1000, t0).is_some());
    source.while_busy_for_test(|| {
        assert!(cache
            .read(&source, known, 1001, t0 + Duration::from_millis(1))
            .is_none());
    });
    assert!(cache
        .read(&source, known, 1002, t0 + Duration::from_millis(2))
        .is_none());
    assert!(cache.read(&source, known, 1200, t0 + PERIOD).is_some());
    // Same frame counters on a different span do not prove a completed observation.
    sample.measurement_epoch += 1;
    source.publish_meter_feed(sample, true);
    assert!(cache
        .read(&source, known, 1201, t0 + PERIOD + Duration::from_millis(1))
        .is_none());

    let (source, _) = publication();
    let metadata = Arc::new(WatchMetadata::default());
    metadata.set_measurement(Some(Measurement::TwoMix));
    let display = LocalWatchDisplay::new(Some(source), metadata.clone(), 2);
    let run = || {
        decode(display.extend_post(
            BASE.into(),
            SignalState::Active,
            Path::new("synthetic/x"),
            OWNER,
        ))
    };
    assert!(run().get("mix_display").is_some());
    let mut update = metadata.inner.lock().unwrap();
    Arc::make_mut(&mut update).measurement = Some(Measurement::Track);
    assert!(
        run().get("mix_display").is_none(),
        "context-lock contention never lends old scope to numeric facts"
    );
}

#[path = "mix_display_audit_tests.rs"]
mod audit;
#[path = "mix_display_sample_tests.rs"]
mod samples;

#[test]
fn watch_track_freq_wire_has_only_spectrum_and_tracks_confirmed_measurement_edges() {
    let (source, _) = publication();
    let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(Some(source), Arc::clone(&metadata), 2)
        .with_spectrum(Arc::clone(&runtime));
    let path = Path::new("synthetic/track.json");
    let post = || decode(display.extend_post(BASE.into(), SignalState::Active, path, OWNER));
    let freq = WatchView::from_codes(3, 8, 1, 0).unwrap();
    let level = WatchView::from_codes(1, 1, 1, 0).unwrap();
    let view = |page, blind| {
        metadata.set_link_window(Some(13), None, Some(page), super::super::Cause::User, blind)
    };
    let seq = |row: &Value| {
        let seq = row["mix_display"]["seq"].as_u64().unwrap();
        assert!(seq <= row["link"]["seq"].as_u64().unwrap());
        seq
    };

    metadata.set_measurement(Some(Measurement::Track));
    view(freq, false);
    runtime.seed_watch_spectrum_for_test(Instant::now());
    let track = post();
    assert_eq!(track["context"]["measurement"], "track");
    assert_eq!(track["mix_display"]["version"], 1);
    assert!(track["mix_display"]["sampled_at_ms"].is_u64());
    assert_eq!(track["mix_display"].as_object().unwrap().len(), 4);
    assert!(track["mix_display"].get("level").is_none());
    assert!(track["mix_display"].get("space").is_none());
    assert_eq!(track["mix_display"]["spectrum"]["band_count"], 256);
    assert!(
        decode(display.extend(BASE.into(), SignalState::Active, path, OWNER))
            .get("mix_display")
            .is_none(),
        "legacy role alone never grants a POST facet"
    );

    metadata.set_measurement(Some(Measurement::TwoMix));
    runtime.seed_watch_spectrum_for_test(Instant::now());
    let mix = post();
    assert_eq!(mix["context"]["measurement"], "2mix");
    assert!(mix["mix_display"]["level"].is_object());
    assert!(mix["mix_display"]["space"].is_object());
    assert_eq!(
        mix["mix_display"]["spectrum"],
        track["mix_display"]["spectrum"]
    );
    assert!(seq(&mix) > seq(&track));

    metadata.set_measurement(Some(Measurement::Track));
    runtime.seed_watch_spectrum_for_test(Instant::now());
    let track_again = post();
    assert_eq!(track_again["mix_display"].as_object().unwrap().len(), 4);
    assert!(track_again["mix_display"]["spectrum"]["bands"].is_string());
    assert!(seq(&track_again) > seq(&mix));

    // A retained runtime frame alone is not proof that the editor still shows FREQ.
    view(level, false);
    assert!(post().get("mix_display").is_none());
    view(freq, true);
    assert!(post().get("mix_display").is_none());
    metadata.set_measurement(Some(Measurement::TwoMix));
    let blind_mix = post();
    assert!(blind_mix["mix_display"]["level"].is_object());
    assert!(blind_mix["mix_display"]["space"].is_object());
    assert!(blind_mix["mix_display"]["spectrum"].is_null());
}

#[test]
fn watch_track_freq_retires_at_250ms_and_while_spectrum_is_being_written() {
    for busy in [false, true] {
        let (source, _) = publication();
        let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
        let t0 = Instant::now();
        let mut cache = Cache::default();
        let mut writer = Writer::default();
        runtime.seed_watch_spectrum_for_test(t0);
        let mut tick = |ms| {
            let cached = cache
                .read_track_spectrum(
                    &source,
                    observation(&source),
                    1000 + ms,
                    t0 + Duration::from_millis(ms),
                    &runtime,
                )
                .unwrap();
            let frame = Frame {
                measurement: Some(Measurement::Track),
                ..frame(cached)
            };
            decode(writer.append(BASE, OWNER, &frame, FACETS).unwrap())
        };
        let first = tick(0);
        assert!(first["mix_display"]["spectrum"]["bands"].is_string());
        let next = if busy {
            let mut locked_row = None;
            runtime.while_watch_spectrum_busy_for_test(|| {
                locked_row = Some(tick(50));
            });
            locked_row.expect("locked Watch snapshot was taken")
        } else {
            assert!(tick(249)["mix_display"]["spectrum"]["bands"].is_string());
            tick(250)
        };
        assert!(next["mix_display"]["spectrum"].is_null());
        assert_eq!(next["mix_display"].as_object().unwrap().len(), 4);
        let seq = next["mix_display"]["seq"].as_u64().unwrap();
        assert!(seq > first["mix_display"]["seq"].as_u64().unwrap());
        assert!(seq <= next["link"]["seq"].as_u64().unwrap());
    }
}

#[test]
fn watcher_owner_restart_requires_a_fresh_measurement_before_republishing_numbers() {
    let (source, mut fresh) = publication();
    let metadata = Arc::new(WatchMetadata::default());
    metadata.set_measurement(Some(Measurement::TwoMix));
    let display = LocalWatchDisplay::new(Some(Arc::clone(&source)), metadata, 2);
    let run = |owner: &str| {
        decode(display.extend_post(
            BASE.into(),
            SignalState::Active,
            Path::new("synthetic/watch-owner"),
            owner,
        ))
    };
    let first = run(OWNER);
    assert!(first.get("mix_display").is_some());
    assert!(first["meter_display"]["sampled_at_ms"].is_u64());
    let restarted = run("new-fixture-owner");
    assert!(
        restarted.get("mix_display").is_none(),
        "owner must not republish a former 2MIX snapshot"
    );
    assert!(
        restarted["meter_display"]["sampled_at_ms"].is_null(),
        "owner must not restamp a former Watch sample"
    );
    assert!(
        run("new-fixture-owner").get("mix_display").is_none(),
        "a repeated old snapshot is not proof of fresh audio"
    );
    fresh.observed_frames += 4_800;
    fresh.active_frames += 4_800;
    fresh.summary.lufs_i = Some(-24.0);
    source.publish_meter_feed(fresh, true);
    let new = run("new-fixture-owner");
    assert_eq!(new["mix_display"]["level"]["lufs_i"], -24.0);
    assert!(new["meter_display"]["sampled_at_ms"].is_u64());
}

#[test]
fn unchanged_watch_mix_returns_with_the_same_sequence_after_budget_omission() {
    let (source, _) = publication();
    let mut cache = Cache::default();
    let now = Instant::now();
    let data = cache
        .read(&source, observation(&source), 1000, now)
        .unwrap();
    let mut writer = Writer::default();
    let one = writer.append(BASE, OWNER, &frame(data), FACETS).unwrap();
    let first = decode(one.clone());
    let pad = "x".repeat(MAX_WATCH_BYTES - one.len() + 64);
    let padded = format!("{},\"pad\":\"{pad}\"}}", BASE.trim_end_matches('}'));
    let omitted = decode(writer.append(&padded, OWNER, &frame(data), FACETS).unwrap());
    assert!(omitted.get("mix_display").is_none());
    assert_eq!(omitted["link"]["omitted"], json!(["mix_display"]));
    let restored = decode(writer.append(BASE, OWNER, &frame(data), FACETS).unwrap());
    assert_eq!(restored["link"]["seq"], first["link"]["seq"]);
    assert_eq!(restored["mix_display"], first["mix_display"]);
}

#[test]
fn unchanged_watch_track_freq_returns_with_same_sequence_after_budget_omission() {
    let (source, _) = publication();
    let now = Instant::now();
    let spectrum = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    spectrum.seed_watch_spectrum_for_test(now);
    let mut cache = Cache::default();
    let data = cache
        .read_track_spectrum(&source, observation(&source), 1000, now, &spectrum)
        .unwrap();
    let stable = Frame {
        measurement: Some(Measurement::Track),
        ..frame(data)
    };
    let mut writer = Writer::default();
    let one = writer.append(BASE, OWNER, &stable, FACETS).unwrap();
    let first = decode(one.clone());
    assert_eq!(first["context"]["measurement"], "track");
    assert!(first["mix_display"]["spectrum"]["bands"].is_string());
    assert!(first["mix_display"].get("level").is_none());
    assert!(first["mix_display"].get("space").is_none());

    let pad = "x".repeat(MAX_WATCH_BYTES - one.len() + 64);
    let padded = format!("{},\"pad\":\"{pad}\"}}", BASE.trim_end_matches('}'));
    let omitted = decode(writer.append(&padded, OWNER, &stable, FACETS).unwrap());
    assert!(omitted.get("mix_display").is_none());
    assert_eq!(omitted["link"]["omitted"], json!(["mix_display"]));
    assert_eq!(omitted["link"]["seq"], first["link"]["seq"]);
    assert_eq!(omitted["context"]["measurement"], "track");

    let restored = decode(writer.append(BASE, OWNER, &stable, FACETS).unwrap());
    assert_eq!(restored["link"]["seq"], first["link"]["seq"]);
    assert_eq!(restored["mix_display"], first["mix_display"]);
    assert_eq!(restored["link"]["omitted"], json!([]));
}

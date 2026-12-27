use super::reference_series::SeriesState;
use super::reference_series_wire::{SeriesOffer, SeriesWire};
use super::{ReferenceVersionPart, VersionInput, VersionPairInput, VersionRange};
use std::time::{Duration, Instant};

const ALIGNING: &str = r#"{"version":1,"reference_revision":29,"snapshot_revision":9,"alignment":"aligning","group":"state","channels":2,"level":"unknown","pair_range":null,"whole_selection":null,"part":0,"parts":1,"offset":0,"total_count":0,"data":null}"#;
const WHOLE: &str = r#"{"version":1,"reference_revision":29,"snapshot_revision":10,"alignment":"aligned","group":"whole","channels":2,"level":"matched","pair_range":{"start_sample":0,"end_sample_exclusive":4800,"rate_hz":48000},"whole_selection":{"start_sample":0,"end_sample_exclusive":4800,"rate_hz":48000},"part":0,"parts":1,"offset":0,"total_count":1,"data":{"source_rate_hz":48000,"source_total_frames":4800,"frames_per_bin":4800,"a_pass":"AQ==","values":{"peak":{"a":"AAAAPw==","v":"zczMPg=="},"rms":{"a":"AAAAPg==","v":"zczMPQ=="}}}}"#;

fn state() -> VersionInput {
    VersionInput {
        snapshot_revision: 9,
        alignment: 3,
        group: 0,
        channels: 2,
        level: 0,
        part: 0,
        parts: 1,
        offset: 0,
        total_count: 0,
        pair_range: None,
        whole_selection: None,
        source_total_frames: 0,
        source_rate_hz: 0,
        source_frames_per_bin: 0,
        pair_frames_per_tick: 0,
        centers: Vec::new(),
        a_pass: Vec::new(),
        series: Vec::new(),
        gain: f64::NAN,
        a_balance: [f64::NAN; 4],
        v_balance: [f64::NAN; 4],
        a_blauert: f64::NAN,
        v_blauert: f64::NAN,
    }
}
fn range(end: i64) -> VersionRange {
    VersionRange {
        start_sample: 0,
        end_sample_exclusive: end,
        rate_hz: 48_000,
    }
}
fn pair(a: f32, v: f32, count: usize) -> VersionPairInput {
    VersionPairInput {
        a: vec![a; count],
        v: vec![v; count],
        a_stats: [f64::NAN; 3],
        v_stats: [f64::NAN; 3],
    }
}
fn whole() -> VersionInput {
    VersionInput {
        snapshot_revision: 10,
        alignment: 1,
        group: 2,
        level: 1,
        total_count: 1,
        pair_range: Some(range(4800)),
        whole_selection: Some(range(4800)),
        source_total_frames: 4800,
        source_rate_hz: 48_000,
        source_frames_per_bin: 4800,
        a_pass: vec![1],
        series: vec![pair(0.5, 0.4, 1), pair(0.125, 0.1, 1)],
        ..state()
    }
}
fn fragment(index: u32) -> VersionInput {
    let count = if index == 0 { 192 } else { 1 };
    VersionInput {
        snapshot_revision: 11,
        part: index,
        parts: 2,
        offset: 192 * index,
        total_count: 193,
        pair_range: Some(range(193 * 4800)),
        whole_selection: Some(range(193 * 4800)),
        source_total_frames: 193 * 4800,
        a_pass: vec![1; count],
        series: vec![pair(0.5, 0.4, count), pair(0.125, 0.1, count)],
        ..whole()
    }
}
fn wire() -> String {
    r#"{"link":{"caps":["mix_display/1"]},"mix_display":{"reference_lu":{"reference_revision":29}}}"#.into()
}
fn offer(source: &SeriesState, now: Instant, max_bytes: usize) -> SeriesOffer<'_> {
    SeriesOffer {
        source,
        revision: Some(29),
        mix_selected: true,
        in_link_from: 0,
        now,
        max_bytes,
    }
}

#[test]
fn exact_aligning_and_whole_synthetic_contracts() {
    assert_eq!(
        ReferenceVersionPart::new(29, state()).unwrap().json,
        ALIGNING
    );
    assert_eq!(ReferenceVersionPart::new(29, whole()).unwrap().json, WHOLE);
    let mut invalid = whole();
    invalid.a_pass[0] = 0;
    assert!(ReferenceVersionPart::new(29, invalid).is_none());
}

#[test]
fn incomplete_and_late_groups_are_not_published_and_withdrawal_is_same_revision() {
    let now = Instant::now();
    let mut source = SeriesState::default();
    assert!(source.set_version(ReferenceVersionPart::new(29, fragment(0)), Some(29), now));
    assert!(source.version.is_none());
    assert!(!source.set_version(
        ReferenceVersionPart::new(29, fragment(1)),
        Some(29),
        now + Duration::from_millis(2500)
    ));
    assert!(source.version.is_none());
    let mut source = SeriesState::default();
    assert!(source.set_version(ReferenceVersionPart::new(29, fragment(0)), Some(29), now));
    assert!(source.set_version(ReferenceVersionPart::new(29, fragment(1)), Some(29), now));
    let mut writer = SeriesWire::default();
    let mut output = wire();
    let limit = output.len();
    writer.append(&mut output, offer(&source, now, limit));
    assert_eq!(output, wire());
    for index in 0..2 {
        let mut output = wire();
        writer.append(&mut output, offer(&source, now, 16_384));
        let json: serde_json::Value = serde_json::from_str(&output).unwrap();
        assert_eq!(json["reference_version"]["part"], index);
        assert_eq!(json["reference_version"]["total_count"], 193);
    }
    assert!(!source.set_version(ReferenceVersionPart::new(30, state()), Some(29), now));
    let mut output = wire();
    writer.append(&mut output, offer(&source, now, 16_384));
    assert!(output.contains("\"reference_version\":null"));
}

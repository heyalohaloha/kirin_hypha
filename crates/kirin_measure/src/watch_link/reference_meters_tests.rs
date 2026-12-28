use super::reference_wire_parts::{MetersOffer, StampedMeters, WireReference};
use super::{
    ReferenceLu, ReferenceLuWindow, ReferenceLuZero, ReferenceMeterInput, ReferenceMeters,
    WatchMetadata, MAX_WATCH_BYTES,
};
use std::time::{Duration, Instant};

const EXPECTED: &str = r#"{"version":1,"reference_revision":28,"scope":"cue","level":"matched","side":"c","channels":2,"sample_rate_hz":48000,"end_sample_exclusive":288000,"values":{"lufs_s":-16.71,"vu":null,"space":null,"spectrum":null,"lufs_i":null,"true_peak":-1.93,"psr":14.32,"crest":11.7}}"#;

fn cue() -> ReferenceMeterInput<'static> {
    let missing = f64::NAN;
    ReferenceMeterInput {
        scope: 1,
        level: 1,
        side: 2,
        channels: 2,
        sample_rate_hz: 48_000,
        end_sample_exclusive: 288_000,
        lufs_s: -16.71,
        lufs_i: missing,
        true_peak: -1.93,
        psr: 14.32,
        crest: 11.7,
        vu: [missing; 2],
        correlation: missing,
        balance: missing,
        balance_state: 0,
        field_observations: 0,
        field: &[],
        mono_sum: [missing; 32],
        mono_below: missing,
        spectrum_scope: 0,
        spectrum_mode: 0,
        primary: &[],
        side_spectrum: &[],
    }
}

#[test]
fn exact_cue_matched_contract_and_invalid_values_do_not_turn_into_zero() {
    assert_eq!(
        serde_json::to_string(&ReferenceMeters::new(28, cue()).unwrap()).unwrap(),
        EXPECTED
    );
    let mut invalid = cue();
    invalid.true_peak = f64::INFINITY;
    assert!(ReferenceMeters::new(28, invalid).is_none());
    let mut missing = cue();
    missing.true_peak = f64::NAN;
    let missing = serde_json::to_value(ReferenceMeters::new(28, missing).unwrap()).unwrap();
    assert!(missing["values"]["true_peak"].is_null());
    let mut narrow = cue();
    narrow.channels = 1;
    narrow.vu[1] = -12.;
    assert!(ReferenceMeters::new(28, narrow).is_none());
}

#[test]
fn only_same_reference_revision_admits_and_switch_retires() {
    let meta = WatchMetadata::default();
    let lu = |rev| {
        ReferenceLu::new(
            ReferenceLuWindow::Integrated,
            ReferenceLuZero::Ready,
            -0.24,
            -16.42,
            rev,
            "見本 C",
        )
    };
    assert!(!meta.set_reference_meters(ReferenceMeters::new(28, cue())));
    meta.set_reference_lu(lu(28));
    assert!(!meta.set_reference_meters(ReferenceMeters::new(27, cue())));
    assert!(meta.set_reference_meters(ReferenceMeters::new(28, cue())));
    assert!(meta.inner.lock().unwrap().reference_meters.is_some());
    meta.set_reference_lu(lu(29));
    assert!(meta.inner.lock().unwrap().reference_meters.is_none());
    assert!(meta.set_reference_meters(None));
}

fn offer(row: Option<&StampedMeters>, max_bytes: usize, stamp: Instant) -> MetersOffer<'_> {
    MetersOffer {
        row,
        revision: Some(28),
        mix_selected: true,
        in_link_from: 0,
        now: stamp,
        max_bytes,
    }
}

#[test]
fn legacy_mix_budget_retirement_and_total_capacity_remain_independent() {
    let row = StampedMeters::new(ReferenceMeters::new(28, cue()).unwrap());
    let now = Instant::now();
    let build = |pad| {
        let mix = format!(
            r#"{{"reference_lu":{{"reference_revision":28}},"legacy":"{}"}}"#,
            "x".repeat(pad)
        );
        format!(r#"{{"v":2,"link":{{"caps":["mix_display/1"]}},"mix_display":{mix}}}"#)
    };
    let max_legacy_mix = 3_072;
    let legacy_overhead = r#"{"reference_lu":{"reference_revision":28},"legacy":""}"#.len();
    let mut wire = build(max_legacy_mix - legacy_overhead);
    let previous: serde_json::Value = serde_json::from_str(&wire).unwrap();
    assert_eq!(previous["mix_display"].to_string().len(), max_legacy_mix);
    let status =
        WireReference::default().append(&mut wire, offer(Some(&row), MAX_WATCH_BYTES, now));
    let published: serde_json::Value = serde_json::from_str(&wire).unwrap();
    assert_eq!(published["mix_display"], previous["mix_display"]);
    assert_eq!(
        published["reference_meters"],
        serde_json::from_str::<serde_json::Value>(EXPECTED).unwrap()
    );
    assert!(wire.contains(r#""reference_meters/1""#));

    let mut too_large = build(MAX_WATCH_BYTES - build(0).len() - 1);
    let same = too_large.clone();
    status.append(&mut too_large, offer(Some(&row), MAX_WATCH_BYTES, now));
    assert_eq!(too_large, same);

    let mut withdrawn = build(0);
    let next = status.append(
        &mut withdrawn,
        offer(Some(&row), MAX_WATCH_BYTES, now + Duration::from_secs(2)),
    );
    assert!(withdrawn.contains(r#""reference_meters":null"#));
    let mut absent = build(0);
    next.append(&mut absent, offer(None, MAX_WATCH_BYTES, now));
    assert!(!absent.contains("reference_meters"));
}

#[test]
fn board_observation_outside_wire_aperture_does_not_erase_independent_values() {
    use crate::channel_layout::ChannelLayout;
    use crate::reference_board_receipt::{
        BoardClock, BoardFact, BoardIdentity, BoardMetric, BoardWarmup, BoardWindow,
        ReferenceBoardReceipt, ReferenceBoardRole, SampleRange,
    };
    use crate::CaptureClockSource;

    let identity = BoardIdentity {
        clock: BoardClock {
            owner: 1,
            clock_id: 1,
            timeline_epoch: 1,
            kind: CaptureClockSource::AudioRenderTimeline,
        },
        generation: 1,
        role: ReferenceBoardRole::C,
        selection: 1,
        mapping: 1,
        gain_epoch: 1,
    };
    let window = BoardWindow {
        identity,
        host: SampleRange {
            start: 4_800,
            end: 19_200,
        },
        mapped_source: SampleRange {
            start: 4_800,
            end: 19_200,
        },
        sample_rate: 48_000,
        layout: ChannelLayout::stereo(),
        metric: BoardMetric::Vu,
        filter_origin_host: 0,
    };
    let receipt = ReferenceBoardReceipt {
        identity,
        sequence: 4,
        warmup: BoardWarmup {
            observed_frames: 19_200,
            exact_100ms_cells: 4,
            has_full_spectral_aperture: false,
            cue_sealed_at_exact_end: false,
        },
        vu: Some(BoardFact {
            window,
            value: [Some(-160.0), Some(-22.0)],
        }),
        lufs_s: None,
        true_peak: Some(BoardFact {
            window: BoardWindow {
                metric: BoardMetric::TruePeak,
                host: SampleRange {
                    start: 0,
                    end: 19_200,
                },
                mapped_source: SampleRange {
                    start: 0,
                    end: 19_200,
                },
                ..window
            },
            value: -13.2,
        }),
        psr: None,
        crest: None,
        frequency: None,
        lufs_i: None,
        space: None,
    };
    let json =
        serde_json::to_value(ReferenceMeters::from_board_receipt(28, &receipt, window).unwrap())
            .unwrap();
    assert!(json["values"]["vu"][0].is_null());
    assert_eq!(json["values"]["vu"][1], -22.0);
    assert_eq!(json["values"]["true_peak"], -13.2);
}

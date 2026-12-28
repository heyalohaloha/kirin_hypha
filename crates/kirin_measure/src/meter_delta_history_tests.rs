use super::*;
use crate::channel_layout::ChannelLayout;
use crate::{MeterClockStart, MeterHistoryRange};

fn post_point(observed: u64, endpoint: i64, value: f64) -> MeterHistoryEntry {
    let exact = |value| MeterHistoryRange {
        min: Some(value),
        max: Some(value),
        mean: Some(value),
    };
    MeterHistoryEntry {
        resolution: MeterHistoryResolution::Hz10,
        measurement_epoch: 11,
        generation: 3,
        run_id: 7,
        observation_count: 1,
        segment_id: 1,
        connects_previous: false,
        valid_count: [1; 5],
        first_observed_frames: observed,
        last_observed_frames: observed,
        first_timeline_endpoint_samples: Some(endpoint),
        last_timeline_endpoint_samples: Some(endpoint),
        timeline_source: CaptureClockSource::ProjectTimeline,
        clip_event_count: [0; crate::meter_history::METER_HISTORY_CHANNELS],
        lufs_m: exact(value),
        lufs_s: exact(value - 1.0),
        true_peak: exact(value + 10.0),
        correlation: exact(0.8),
        psr: exact(8.0),
    }
}

fn pre_point(endpoint: i64, value: f64) -> WirePoint {
    WirePoint {
        generation: 2,
        run_id: 5,
        observed_frames: endpoint as u64,
        endpoint_samples: endpoint,
        source: CaptureClockSource::ProjectTimeline as u8,
        lufs_m: Some(value),
        lufs_s: Some(value - 1.0),
        true_peak: Some(value + 10.0),
        correlation: Some(0.5),
        psr: Some(9.5),
        pass: None,
    }
}

#[test]
fn joins_only_the_same_unique_presentation_endpoint() {
    let mut delta = DeltaHistoryState::default();
    delta.bind(PairKey {
        instance_id: "pre".into(),
        instance_dir: "/tmp/pre".into(),
        owner_id: "owner".into(),
        daw_session_id: "song".into(),
        post_binding: None,
    });
    delta.ingest(
        &[pre_point(4_800, -20.0), pre_point(9_600, -18.0)],
        &[
            post_point(4_800, 4_800, -18.5),
            post_point(9_600, 9_600, -17.0),
        ],
        48_000,
    );
    let history = delta.history.recent(MeterHistoryResolution::Hz10, 10);
    assert_eq!(history.len(), 2);
    assert_eq!(history[0].lufs_m.mean, Some(1.5));
    assert_eq!(history[1].lufs_m.mean, Some(1.0));
    assert!((history[0].correlation.mean.unwrap() - 0.3).abs() < 1.0e-12);
    // The chain's dynamics at the same moment: POST 8.0 against PRE 9.5.
    assert_eq!(history[0].psr.mean, Some(-1.5));
}

#[test]
fn a_pre_publication_without_psr_still_joins_and_leaves_only_psr_empty() {
    // A PRE built before PSR entered the history publishes `plr` and no `psr`. Its other facts
    // stay usable; POST - PRE for PSR is simply not a fact.
    let point: WirePoint = serde_json::from_str(
        r#"{"generation":2,"run_id":5,"observed_frames":4800,"endpoint_samples":4800,"source":1,
            "lufs_m":-14.0,"lufs_s":-15.0,"true_peak":-4.0,"correlation":0.5,"plr":10.5}"#,
    )
    .unwrap();
    assert!(point.valid());
    assert_eq!(point.psr, None);
    assert_eq!(point.lufs_m, Some(-14.0));
}

#[test]
fn repeated_or_missing_endpoints_never_create_a_delta_fact() {
    let mut delta = DeltaHistoryState::default();
    let repeated = pre_point(4_800, -20.0);
    delta.ingest(
        &[repeated.clone(), repeated],
        &[
            post_point(4_800, 4_800, -18.0),
            post_point(9_600, 9_600, -17.0),
        ],
        48_000,
    );
    assert!(delta
        .history
        .recent(MeterHistoryResolution::Hz10, 10)
        .is_empty());
}

#[test]
fn consumed_occurrences_allow_exact_short_loops_without_cross_loop_guessing() {
    let mut delta = DeltaHistoryState::default();
    let first_pre = [pre_point(4_800, -20.0), pre_point(9_600, -19.0)];
    let first_post = [
        post_point(4_800, 4_800, -18.0),
        post_point(9_600, 9_600, -17.0),
    ];
    delta.ingest(&first_pre, &first_post, 48_000);

    let mut second_pre_0 = pre_point(4_800, -21.0);
    second_pre_0.run_id = 6;
    second_pre_0.observed_frames = 14_400;
    let mut second_pre_1 = pre_point(9_600, -20.0);
    second_pre_1.run_id = 6;
    second_pre_1.observed_frames = 19_200;
    let mut second_post_0 = post_point(14_400, 4_800, -18.5);
    second_post_0.run_id = 8;
    let mut second_post_1 = post_point(19_200, 9_600, -17.5);
    second_post_1.run_id = 8;

    let all_pre = [
        first_pre[0].clone(),
        first_pre[1].clone(),
        second_pre_0,
        second_pre_1,
    ];
    let all_post = [first_post[0], first_post[1], second_post_0, second_post_1];
    delta.ingest(&all_pre, &all_post, 48_000);
    let history = delta.history.recent(MeterHistoryResolution::Hz10, 10);
    assert_eq!(history.len(), 4);
    assert_eq!(history[2].lufs_m.mean, Some(2.5));
    assert_ne!(history[1].run_id, history[2].run_id);

    let mut ambiguous_pre = pre_point(4_800, -22.0);
    ambiguous_pre.run_id = 7;
    ambiguous_pre.observed_frames = 24_000;
    let mut another_ambiguous_pre = ambiguous_pre.clone();
    another_ambiguous_pre.run_id = 8;
    another_ambiguous_pre.observed_frames = 28_800;
    let mut unmatched_post = post_point(24_000, 4_800, -18.0);
    unmatched_post.run_id = 9;
    delta.ingest(
        &[ambiguous_pre, another_ambiguous_pre],
        &[unmatched_post],
        48_000,
    );
    assert_eq!(
        delta.history.recent(MeterHistoryResolution::Hz10, 10).len(),
        4
    );
}

#[test]
fn pair_change_discards_history_instead_of_blending_sources() {
    let mut delta = DeltaHistoryState::default();
    delta.bind(PairKey {
        instance_id: "pre-a".into(),
        instance_dir: "/tmp/pre-a".into(),
        owner_id: "owner-a".into(),
        daw_session_id: "song".into(),
        post_binding: None,
    });
    delta.ingest(
        &[pre_point(4_800, -20.0)],
        &[post_point(4_800, 4_800, -18.0)],
        48_000,
    );
    assert_eq!(
        delta.history.recent(MeterHistoryResolution::Hz10, 10).len(),
        1
    );
    delta.bind(PairKey {
        instance_id: "pre-b".into(),
        instance_dir: "/tmp/pre-b".into(),
        owner_id: "owner-b".into(),
        daw_session_id: "song".into(),
        post_binding: None,
    });
    assert!(delta
        .history
        .recent(MeterHistoryResolution::Hz10, 10)
        .is_empty());
}

fn sine(amplitude: f64) -> Vec<f64> {
    let mut samples = Vec::with_capacity(48_000 * 2);
    for frame in 0..48_000 {
        let value =
            amplitude * (2.0 * std::f64::consts::PI * 1_000.0 * frame as f64 / 48_000.0).sin();
        samples.extend_from_slice(&[value, value]);
    }
    samples
}

#[test]
fn atomic_publication_and_exact_target_join_work_end_to_end() {
    let directory = tempfile::tempdir().unwrap();
    let pre_session = Arc::new(Mutex::new(
        MeterSession::new(48_000, ChannelLayout::stereo()).unwrap(),
    ));
    pre_session.lock().unwrap().push_active_at(
        &sine(0.25).repeat(4),
        MeterClockStart {
            position_samples: Some(0),
            epoch: Some(1),
            source: CaptureClockSource::ProjectTimeline,
            ..MeterClockStart::default()
        },
    );
    let pre = MeterDeltaHistoryExchange::new(48_000, pre_session);
    pre.service_pre_endpoint("pre", "song", "owner", directory.path())
        .unwrap();
    let pre_json = directory.path().join("pre.json");
    fs::write(
        &pre_json,
        br#"{"instance_id":"pre","daw_session_id":"song","watch_owner_id":"owner","signal_state":"active"}"#,
    )
    .unwrap();

    let post_session = Arc::new(Mutex::new(
        MeterSession::new(48_000, ChannelLayout::stereo()).unwrap(),
    ));
    post_session.lock().unwrap().push_active_at(
        &sine(0.5).repeat(4),
        MeterClockStart {
            position_samples: Some(0),
            epoch: Some(9),
            source: CaptureClockSource::ProjectTimeline,
            ..MeterClockStart::default()
        },
    );
    let post = MeterDeltaHistoryExchange::new(48_000, post_session);
    post.service_post_endpoint(super::chain_exchange_tests::bound_target(&pre_json));
    let joined = post.recent(MeterHistoryResolution::Hz10, 20);
    // PSR は 3 秒そろうまで出ないので、4 秒を入れて末尾の 20 点を見る（N1825）。
    assert_eq!(joined.len(), 20);
    let loudness_delta = joined.last().unwrap().lufs_m.mean.unwrap();
    assert!((loudness_delta - 6.020_599_913).abs() < 0.01);
    assert!(joined.last().unwrap().psr.mean.unwrap().abs() < 0.01);

    fs::write(
        &pre_json,
        br#"{"instance_id":"pre","daw_session_id":"song","watch_owner_id":"replacement","signal_state":"active"}"#,
    )
    .unwrap();
    let replacement_post = MeterDeltaHistoryExchange::new(
        48_000,
        Arc::new(Mutex::new(
            MeterSession::new(48_000, ChannelLayout::stereo()).unwrap(),
        )),
    );
    replacement_post.service_post_endpoint(super::chain_exchange_tests::bound_target(&pre_json));
    assert!(replacement_post
        .recent(MeterHistoryResolution::Hz10, 20)
        .is_empty());
}

fn mono_sine(amplitude: f64) -> Vec<f64> {
    let mut samples = Vec::with_capacity(48_000);
    for frame in 0..48_000 {
        samples.push(
            amplitude * (2.0 * std::f64::consts::PI * 1_000.0 * frame as f64 / 48_000.0).sin(),
        );
    }
    samples
}

/// 同じ音を通しても、mono で測った PRE と stereo で測った POST は loudness で 3.01 LU ずれる
/// （mono は 1ch として測り +3.01 dB バイアスを入れない）。引き算するとその 3.01 LU が
/// 「連鎖が加えたもの」として出る。**加えていない。** B-968 で配置が違う 2 本は結合しない。
///
/// これは surround 以前の話で、出荷中の mono / stereo だけで起きる（`isBusesLayoutSupported`
/// は両方を受理する）。mono トラックに PRE、stereo バスに POST は通常の配置である。
#[test]
fn a_different_layout_is_not_subtracted_because_the_gap_is_the_map_not_the_chain() {
    fn publish_mono_pre(directory: &std::path::Path) -> std::path::PathBuf {
        let pre_session = Arc::new(Mutex::new(
            MeterSession::new(48_000, ChannelLayout::mono()).unwrap(),
        ));
        pre_session.lock().unwrap().push_active_at(
            &mono_sine(0.25),
            MeterClockStart {
                position_samples: Some(0),
                epoch: Some(1),
                source: CaptureClockSource::ProjectTimeline,
                ..MeterClockStart::default()
            },
        );
        let pre = MeterDeltaHistoryExchange::new(48_000, pre_session);
        pre.service_pre_endpoint("pre", "song", "owner", directory)
            .unwrap();
        let pre_json = directory.join("pre.json");
        fs::write(
            &pre_json,
            br#"{"instance_id":"pre","daw_session_id":"song","watch_owner_id":"owner","signal_state":"active"}"#,
        )
        .unwrap();
        pre_json
    }

    fn join_against(pre_json: &std::path::Path, post: ChannelLayout, audio: &[f64]) -> usize {
        let post_session = Arc::new(Mutex::new(MeterSession::new(48_000, post).unwrap()));
        post_session.lock().unwrap().push_active_at(
            audio,
            MeterClockStart {
                position_samples: Some(0),
                epoch: Some(1),
                source: CaptureClockSource::ProjectTimeline,
                ..MeterClockStart::default()
            },
        );
        let post = MeterDeltaHistoryExchange::new(48_000, post_session);
        post.service_post_endpoint(super::chain_exchange_tests::bound_target(pre_json));
        post.recent(MeterHistoryResolution::Hz10, 20).len()
    }

    // mono の PRE と mono の POST は結合する。拒否されるのが「mono だから」ではないことを先に示す。
    let same = tempfile::tempdir().unwrap();
    let pre_json = publish_mono_pre(same.path());
    assert_eq!(
        join_against(&pre_json, ChannelLayout::mono(), &mono_sine(0.25)),
        10,
        "同じ配置どうしは従来どおり結合する"
    );

    // 同じ音を stereo として測った POST とは結合しない。結合していた頃の差は +3.0103 LU だった。
    let crossed = tempfile::tempdir().unwrap();
    let pre_json = publish_mono_pre(crossed.path());
    assert_eq!(
        join_against(&pre_json, ChannelLayout::stereo(), &sine(0.25)),
        0,
        "違う map で測った 2 本を引き算しない"
    );
}

#[test]
fn rounded_native_hundred_ms_cells_stay_in_one_pair_run() {
    for rate in [44056, 48048] {
        let step = (u64::from(rate) + 5) / 10;
        let mut delta = DeltaHistoryState::default();
        delta.ingest(
            &[
                pre_point(step as i64, -20.0),
                pre_point((2 * step) as i64, -20.0),
            ],
            &[
                post_point(step, step as i64, -18.0),
                post_point(2 * step, (2 * step) as i64, -18.0),
            ],
            rate,
        );
        let history = delta.history.recent(MeterHistoryResolution::Hz10, 10);
        assert_eq!(history.len(), 2);
        assert_eq!(history[0].run_id, history[1].run_id);
        assert!(history[1].connects_previous);
    }
}

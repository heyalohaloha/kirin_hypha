// Exercise both finalizers against the same durable pending snapshots, without worker timing.
use super::*;

struct PendingPair {
    base: PathBuf,
    pre: PluginDataWriter,
    post: PluginDataWriter,
}

impl PendingPair {
    fn new() -> Self {
        Self::with_bound_clock(true)
    }

    fn with_bound_clock(bound: bool) -> Self {
        let base = isolated_dir();
        let mut pre = complete_pair_writer(
            &base,
            Role::Pre,
            "iid-pre-once",
            None,
            Some("iid-post-once".into()),
        );
        let mut post = complete_pair_writer(
            &base,
            Role::Post,
            "iid-post-once",
            Some("iid-pre-once".into()),
            None,
        );
        crate::record_expected::begin_expected_session(
            &base,
            "project_hash_test",
            "session-pair-atomic",
        )
        .unwrap();
        let mut expected = fresh_expected_wav_fixture(48_000);
        expected.wav_time_reference_samples = Some(0);
        let start = expected.created_at_ms - 2_000;
        for writer in [&mut pre, &mut post] {
            set_late_expected_record_time(writer, start, expected.created_at_ms);
            writer.set_expected_wav(Some(expected.clone()));
            let reference = writer.data.trace_wav_reference.as_mut().unwrap();
            reference.bounce_id = expected.bounce_id.clone();
            reference.wav_hash = expected.wav_hash.clone().unwrap();
            writer.data.trace_clock_resolution = Some("producer_plus_output_latency".into());
            writer.data.status = Status::Closed;
            writer.data.commit_status = Some("pair_pending".into());
            writer.set_trace_clock_observations(
                writer
                    .data
                    .frames
                    .iter()
                    .enumerate()
                    .map(|(i, frame)| TraceClockObservation {
                        frame: frame.clone(),
                        producer_position_samples: Some((i as i64 + 1) * 4_800),
                        raw_host_position_samples: Some((i as i64 + 1) * 4_800),
                        capture_epoch: Some(1),
                        clock_source: Some("project_timeline".into()),
                        presentation_latency_source: Some("vst3".into()),
                        input_presentation_latency_samples: Some(0),
                        output_presentation_latency_samples: Some(0),
                    })
                    .collect(),
            );
        }
        // Live writers have already bound their clock journal to this exact WAV before close.
        if bound {
            assert!(normalize_late_expected_pair(
                &mut pre.data,
                &mut post.data,
                &expected
            ));
        }
        for writer in [&mut pre, &mut post] {
            // Writer close stages normalized facts as pending, before either finalizer runs.
            writer.data.commit_status = Some("pair_pending".into());
            let paths = self_paths_for(&writer.paths, &writer.data);
            writer.write_atomic(paths.pair_pending_path).unwrap();
        }
        assert!(closed_pair_can_accept_exact_drop(
            &pre.data,
            &post.data,
            "session-pair-atomic"
        ));
        write_drop_commit_fixture(&base, "session-pair-atomic", &expected, true);
        let inspected = crate::record_drop_commit::inspect_drop_commit_for_closed_pair_session(
            &base,
            "project_hash_test",
            "session-pair-atomic",
        )
        .unwrap()
        .expect("fixture has an exact Drop transaction");
        assert_eq!(inspected, expected);
        assert!(crate::trace_alignment::canonical_wav_alignment(&pre.data, &post.data).is_some());
        let (mut proof_pre, mut proof_post) = (pre.data.clone(), post.data.clone());
        assert!(normalize_late_expected_pair(
            &mut proof_pre,
            &mut proof_post,
            &expected
        ));
        Self { base, pre, post }
    }

    fn recover(&self) -> usize {
        reconcile_drop_committed_closed_session(
            &self.base,
            "project_hash_test",
            "session-pair-atomic",
            "iid-pre-once",
            "iid-post-once",
        )
    }

    fn published_files(&self) -> Vec<(PathBuf, Vec<u8>)> {
        let mut files = vec![pair_commit_manifest_path(&self.pre.paths, &self.pre.data).unwrap()];
        for writer in [&self.pre, &self.post] {
            let paths = self_paths_for(&writer.paths, &writer.data);
            let shelf = pair_trace_shelf_path(&paths, &writer.data).unwrap();
            let member = fs::read(&paths.member_path).unwrap();
            assert_eq!(
                fs::read(&shelf).unwrap(),
                member,
                "TRACE must mirror its member"
            );
            let data: PluginDataFile = serde_json::from_slice(&member).unwrap();
            assert!(verify_checksum(&data));
            assert_eq!(
                data.trace_clock_observations.len(),
                writer.data.trace_clock_observations.len()
            );
            files.extend([paths.member_path, shelf]);
        }
        files
            .into_iter()
            .map(|path| {
                let bytes = fs::read(&path).unwrap();
                (path, bytes)
            })
            .collect()
    }
}

impl Drop for PendingPair {
    fn drop(&mut self) {
        fs::remove_dir_all(&self.base).unwrap();
    }
}

#[test]
fn bound_pending_pair_is_published_only_by_close_in_either_recovery_order() {
    for recover_first in [true, false] {
        let pair = PendingPair::new();
        if recover_first {
            assert_eq!(
                pair.recover(),
                0,
                "bound live Drop belongs to the closing writer"
            );
            assert!(!pair_commit_manifest_path(&pair.pre.paths, &pair.pre.data)
                .unwrap()
                .exists());
        }
        try_finalize_pair_session(&pair.pre.paths, &pair.pre.data).unwrap();
        let before = pair.published_files();
        assert_eq!(pair.recover(), 0);
        // Include the manifest in the byte comparison: even a coherent second publication is wrong.
        assert_eq!(pair.published_files(), before);
    }
}

#[test]
fn late_and_normal_preparation_preserve_identical_clock_journal_bytes() {
    let pair = PendingPair::new();
    let mut late_pre = pair.pre.data.clone();
    let mut late_post = pair.post.data.clone();
    let expected = late_pre.expected_wav.clone().unwrap();
    assert!(normalize_late_expected_pair(
        &mut late_pre,
        &mut late_post,
        &expected
    ));
    assert!(
        prepare_late_expected_pair(&mut late_pre, &mut late_post),
        "{:?}",
        pair_visibility_failure_reasons(&late_pre, &late_post)
    );
    try_finalize_pair_session(&pair.pre.paths, &pair.pre.data).unwrap();
    for (writer, late) in [(&pair.pre, &mut late_pre), (&pair.post, &mut late_post)] {
        let paths = self_paths_for(&writer.paths, &writer.data);
        let candidate = pair
            .base
            .join(format!("candidate-{}.json", late.role.dir_name()));
        write_plugin_data_atomic(&candidate, late).unwrap();
        assert_eq!(
            fs::read(candidate).unwrap(),
            fs::read(paths.member_path).unwrap(),
            "both preparation paths must encode the same measured facts"
        );
    }
}

#[test]
fn stopped_or_partially_bound_drop_still_recovers() {
    for clear_both in [true, false] {
        let mut pair = PendingPair::with_bound_clock(false);
        pair.post.data.expected_wav = None;
        if clear_both {
            pair.pre.data.expected_wav = None;
        }
        for writer in [&mut pair.pre, &mut pair.post] {
            let paths = self_paths_for(&writer.paths, &writer.data);
            writer.write_atomic(paths.pair_pending_path).unwrap();
        }
        assert_eq!(
            pair.recover(),
            2,
            "Stop-before-Drop rescue must remain available"
        );
        pair.published_files();
    }
}

#[test]
fn saved_host_clock_pair_waits_until_a_real_drop_publishes_it() {
    let mut pair = PendingPair::with_bound_clock(false);
    for writer in [&mut pair.pre, &mut pair.post] {
        writer.data.expected_wav = None;
        writer.data.bounce_take.as_mut().unwrap().source = BOUNCE_SOURCE_RENDER_CLOCK.into();
        writer.data.trace_time_axis = Some(crate::trace_alignment::TRACE_HOST_TIME_AXIS.into());
        writer.data.trace_wav_reference = None;
        writer.data.trace_pair_wav_start_basis = None;
        refresh_record_quality(&mut writer.data);
        assert!(
            writer.data.record_quality.as_ref().unwrap().complete,
            "the saved measurement fixture must be complete: {:?}",
            normal_publish_failure_reasons(&writer.data)
        );
        let paths = self_paths_for(&writer.paths, &writer.data);
        writer.write_atomic(paths.pair_pending_path).unwrap();
    }
    assert!(crate::io_thread_post::saved_pair_waits_for_audio(
        &pair.base,
        "project_hash_test",
        "iid-post-once",
        "session-pair-atomic"
    ));
    assert_eq!(pair.recover(), 2);
    pair.published_files();
    assert!(!crate::io_thread_post::saved_pair_waits_for_audio(
        &pair.base,
        "project_hash_test",
        "iid-post-once",
        "session-pair-atomic"
    ));
}

#[test]
fn startup_finishes_bound_pending_pair_without_live_writers() {
    let pair = PendingPair::new();
    assert_eq!(pair.recover(), 0);
    assert!(finalize_pair_pending_sessions(&pair.base) > 0);
    pair.published_files();
    assert_eq!(finalize_pair_pending_sessions(&pair.base), 0);
}

enum ShelfOutcome {
    Complete,
    Hidden,
    MissingSlots,
    Duration,
    DerivedDuration,
    ShortClock,
}

fn check_trace_shelf(
    change: impl FnOnce(&mut PluginDataWriter, &mut PluginDataWriter),
    expected: ShelfOutcome,
) {
    let base = isolated_dir();
    let mut pre = complete_pair_writer(&base, Role::Pre, "pre-a", None, Some("post-a".into()));
    let mut post = complete_pair_writer(&base, Role::Post, "post-a", Some("pre-a".into()), None);
    if matches!(expected, ShelfOutcome::Complete) {
        for writer in [&mut pre, &mut post] {
            writer.data.trace_clock_resolution = Some("producer_plus_output_latency".into());
        }
        crate::record_expected::write_expected_metadata(
            &base,
            "project_hash_test",
            &expected_wav_fixture(),
        )
        .unwrap();
    }
    change(&mut pre, &mut post);
    for writer in [&mut pre, &mut post] {
        writer.data.status = Status::Closed;
        writer.data.commit_status = Some("pair_pending".into());
        let paths = self_paths_for(&writer.paths, &writer.data);
        writer.write_atomic(paths.pair_pending_path).unwrap();
    }
    try_finalize_pair_session(&pre.paths, &pre.data).unwrap();
    for writer in [&pre, &post] {
        let paths = self_paths_for(&writer.paths, &writer.data);
        let shelf = pair_trace_shelf_path(&paths, &writer.data).unwrap();
        if matches!(expected, ShelfOutcome::Hidden) {
            for entry in std::fs::read_dir(shelf.parent().unwrap()).unwrap() {
                let path = entry.unwrap().path();
                assert!(!path.is_file() || !path.extension().is_some_and(|ext| ext == "json"));
            }
            continue;
        }
        let raw = std::fs::read(shelf).unwrap();
        let data: PluginDataFile = serde_json::from_slice(&raw).unwrap();
        let member: PluginDataFile =
            serde_json::from_slice(&std::fs::read(paths.member_path).unwrap()).unwrap();
        assert_eq!(data.commit_status.as_deref(), Some("committed"));
        assert_eq!(data.instance_id, writer.data.instance_id);
        assert!(!data.frames.is_empty());
        assert_eq!(data.frames[0].lufs_m, -20.0);
        assert_eq!(
            serde_json::to_value(&data.frames).unwrap(),
            serde_json::to_value(&member.frames).unwrap()
        );
        assert!(verify_checksum(&data));
        if matches!(expected, ShelfOutcome::Complete) {
            continue;
        }
        let quality = data.record_quality.as_ref().unwrap();
        assert_eq!(quality.status, "usable_fallback");
        assert!(quality.usable && !quality.complete);
        match expected {
            ShelfOutcome::MissingSlots => {
                assert_eq!(quality.expected_frame_count, 152);
                assert_eq!(quality.measured_frame_count, 121);
                assert_eq!(quality.missing_trace_slots, 31);
            }
            ShelfOutcome::Duration | ShelfOutcome::DerivedDuration => {
                let reason = match expected {
                    ShelfOutcome::Duration => "pair_bounce_take_duration_mismatch",
                    _ => "pair_bounce_take_48k_duration_mismatch",
                };
                assert!(data.integrity_reasons.iter().any(|r| r == reason));
            }
            ShelfOutcome::ShortClock => {
                // Only the range the clock covered is there: nothing is padded out to the file.
                assert_eq!(data.frames.len(), writer.data.frames.len());
                assert!((data.frames.len() as u64) * 4_800 < 720_000);
                assert!(
                    data.trace_clock.is_none(),
                    "an unproven host clock is not published"
                );
                assert_eq!(
                    data.expected_wav
                        .as_ref()
                        .unwrap()
                        .expected_duration_samples,
                    720_000
                );
                assert!(data.trace_content_alignment.is_none());
            }
            _ => unreachable!(),
        }
    }
}

#[test]
fn normal_shelf_accepts_matching_native_slots() {
    check_trace_shelf(|_, _| {}, ShelfOutcome::Complete);
}

#[test]
fn trace_shelf_keeps_missing_slots_and_both_values() {
    check_trace_shelf(
        |pre, post| {
            for side in [pre, post] {
                side.set_trace_diagnostics(TraceDiagnostics {
                    raw_trace_count: 121,
                    expected_frame_count: 152,
                    measured_frame_count: 121,
                    missing_slots: 31,
                    explicit_silence_frame_count: 0,
                });
            }
        },
        ShelfOutcome::MissingSlots,
    );
}

#[test]
fn trace_shelf_keeps_native_duration_mismatch() {
    check_trace_shelf(
        |_, post| {
            let mut take = post.data.bounce_take.clone().unwrap();
            take.duration_samples = 96_000;
            take.wav_end_sample = 96_000;
            take.duration_frames_48k = 96_000;
            take.end_t_ms = 2_000;
            post.set_bounce_take(take);
        },
        ShelfOutcome::Duration,
    );
}

#[test]
fn normal_shelf_excludes_bound_rate_mismatch() {
    check_trace_shelf(
        |_, post| {
            let mut take = post.data.bounce_take.clone().unwrap();
            post.data.sample_rate = 44_100;
            take.sample_rate = 44_100;
            take.duration_samples = 44_100;
            take.wav_end_sample = 44_100;
            post.set_bounce_take(take);
        },
        ShelfOutcome::Hidden,
    );
}

#[test]
fn trace_shelf_keeps_different_48k_durations() {
    check_trace_shelf(
        |_, post| {
            let mut take = post.data.bounce_take.clone().unwrap();
            take.duration_frames_48k += 4096;
            post.set_bounce_take(take);
        },
        ShelfOutcome::DerivedDuration,
    );
}

#[test]
fn trace_shelf_keeps_short_render_clock_and_both_values() {
    check_trace_shelf(
        |pre, post| {
            let mut wav = expected_wav_fixture();
            wav.expected_duration_samples = 720_000;
            wav.wav_file_size = Some(2_880_044);
            for side in [pre, post] {
                side.set_expected_wav(Some(wav.clone()));
                let mut take = side.data.bounce_take.clone().unwrap();
                take.source = BOUNCE_SOURCE_RENDER_CLOCK.into();
                side.set_bounce_take(take);
            }
        },
        ShelfOutcome::ShortClock,
    );
}

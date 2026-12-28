use super::*;

fn point_value(value: f64) -> MeasureResult {
    MeasureResult {
        lufs_m: Some(value),
        lufs_s: Some(value - 1.0),
        true_peak: Some(value + 10.0),
        psr: Some(value + 10.0),
        ..MeasureResult::default()
    }
}

fn clip_counts(first: u32, second: u32) -> [u32; METER_HISTORY_CHANNELS] {
    let mut counts = [0; METER_HISTORY_CHANNELS];
    counts[0] = first;
    counts[1] = second;
    counts
}

#[test]
fn product_capacities_match_ten_minutes_two_hours_and_twenty_four_hours() {
    assert_eq!(HISTORY_10_HZ_CAPACITY, 6_000);
    assert_eq!(HISTORY_1_HZ_CAPACITY, 7_200);
    assert_eq!(HISTORY_0_1_HZ_CAPACITY, 8_640);
}

#[test]
fn one_second_bucket_keeps_min_max_mean_and_exact_endpoints() {
    let mut history = MeterHistory::with_config(20, 20, 20, 10, 100);
    for index in 0..10_u64 {
        history.push(
            11,
            1,
            4,
            (index + 1) * 4_800,
            (
                Some(10_000 + ((index + 1) * 4_800) as i64),
                CaptureClockSource::ProjectTimeline,
            ),
            &point_value(index as f64),
            MeterHistoryAux {
                correlation: Some(index as f64 / 10.0),
                clip_event_count: match index {
                    2 => clip_counts(1, 0),
                    8 => clip_counts(0, 2),
                    _ => clip_counts(0, 0),
                },
            },
        );
    }
    let entries = history.recent(MeterHistoryResolution::Hz1, 10);
    assert_eq!(entries.len(), 1);
    let entry = entries[0];
    assert_eq!(entry.observation_count, 10);
    assert_eq!(entry.first_observed_frames, 4_800);
    assert_eq!(entry.last_observed_frames, 48_000);
    assert_eq!(entry.first_timeline_endpoint_samples, Some(14_800));
    assert_eq!(entry.last_timeline_endpoint_samples, Some(58_000));
    assert_eq!(entry.lufs_m.min, Some(0.0));
    assert_eq!(entry.lufs_m.max, Some(9.0));
    assert!(
        (entry.lufs_m.mean.unwrap()
            - 10. * ((0..10).map(|i| 10_f64.powf(i as f64 / 10.)).sum::<f64>() / 10.).log10())
        .abs()
            < 1e-12
    );
    assert_eq!(entry.true_peak.mean, entry.true_peak.max);
    assert_eq!(entry.psr.min, Some(10.0));
    assert_eq!(entry.psr.max, Some(19.0));
    assert_eq!(entry.psr.mean, Some(14.5));
    assert_eq!(entry.clip_event_count, clip_counts(1, 2));
}

#[test]
fn clip_event_counts_saturate_in_aggregated_history_without_wrapping() {
    let mut history = MeterHistory::with_config(4, 4, 4, 2, 2);
    for clip_event_count in [clip_counts(u32::MAX, 10), clip_counts(1, 20)] {
        history.push(
            11,
            1,
            1,
            1,
            (Some(1), CaptureClockSource::ProjectTimeline),
            &point_value(-18.0),
            MeterHistoryAux {
                correlation: None,
                clip_event_count,
            },
        );
    }
    let expected = clip_counts(u32::MAX, 30);
    assert_eq!(
        history.recent(MeterHistoryResolution::Hz1, 1)[0].clip_event_count,
        expected
    );
    assert_eq!(
        history.recent_decimated(MeterHistoryResolution::Hz10, 2, 1)[0].clip_event_count,
        expected
    );
}

#[test]
fn run_change_flushes_partial_bucket_instead_of_joining_a_seek() {
    let mut history = MeterHistory::with_config(20, 20, 20, 10, 100);
    for index in 0..4_u64 {
        history.push(
            11,
            1,
            1,
            index + 1,
            (Some(index as i64), CaptureClockSource::ProjectTimeline),
            &point_value(1.0),
            MeterHistoryAux::default(),
        );
    }
    history.push(
        11,
        1,
        2,
        5,
        (Some(50_000), CaptureClockSource::ProjectTimeline),
        &point_value(2.0),
        MeterHistoryAux::default(),
    );
    let entries = history.recent(MeterHistoryResolution::Hz1, 10);
    assert_eq!(entries.len(), 2);
    assert_eq!(entries[0].run_id, 1);
    assert_eq!(entries[0].observation_count, 4);
    assert_eq!(entries[1].run_id, 2);
    assert_eq!(entries[1].observation_count, 1);
}

#[test]
fn fixed_capacity_drops_only_the_oldest_entry_and_reset_clears_every_tier() {
    let mut history = MeterHistory::with_config(2, 2, 2, 1, 1);
    for index in 0..3_u64 {
        history.push(
            11,
            1,
            1,
            index + 1,
            (None, CaptureClockSource::Unknown),
            &point_value(index as f64),
            MeterHistoryAux::default(),
        );
    }
    let exact = history.recent(MeterHistoryResolution::Hz10, 10);
    assert_eq!(exact.len(), 2);
    assert_eq!(exact[0].last_observed_frames, 2);
    assert_eq!(exact[1].last_observed_frames, 3);
    assert_eq!(history.recent(MeterHistoryResolution::Hz1, 10).len(), 2);
    assert_eq!(history.recent(MeterHistoryResolution::Hz0_1, 10).len(), 2);
    history.reset();
    assert!(history.recent(MeterHistoryResolution::Hz10, 10).is_empty());
    assert!(history.recent(MeterHistoryResolution::Hz1, 10).is_empty());
    assert!(history.recent(MeterHistoryResolution::Hz0_1, 10).is_empty());
}

#[test]
fn full_day_tier_is_bounded_to_pixels_without_losing_endpoints_or_extrema() {
    let mut history = MeterHistory::with_config(8_640, 8_640, 8_640, 1, 1);
    for index in 0..8_640_u64 {
        history.push(
            11,
            1,
            1,
            index + 1,
            (Some(index as i64), CaptureClockSource::ProjectTimeline),
            &point_value(index as f64),
            MeterHistoryAux::default(),
        );
    }
    let display = history.recent_decimated(MeterHistoryResolution::Hz0_1, 8_640, 720);
    assert_eq!(display.len(), 720);
    assert_eq!(display.first().unwrap().first_observed_frames, 1);
    assert_eq!(display.last().unwrap().last_observed_frames, 8_640);
    assert_eq!(display.first().unwrap().lufs_m.min, Some(0.0));
    assert_eq!(display.last().unwrap().lufs_m.max, Some(8_639.0));
    assert!(display.iter().all(|entry| entry.observation_count == 12));
}

#[test]
fn decimation_keeps_every_observation_when_run_boundaries_split_buckets() {
    let mut history = MeterHistory::with_config(20, 20, 20, 10, 100);
    for index in 0..6_u64 {
        history.push(
            11,
            1,
            if index < 3 { 1 } else { 2 },
            index + 1,
            (Some(index as i64), CaptureClockSource::ProjectTimeline),
            &point_value(index as f64),
            MeterHistoryAux::default(),
        );
    }
    let display = history.recent_decimated(MeterHistoryResolution::Hz10, 6, 3);
    assert_eq!(display.len(), 3);
    assert_eq!(
        display
            .iter()
            .map(|entry| entry.observation_count)
            .sum::<u16>(),
        6
    );
    assert_eq!(display.first().unwrap().run_id, 1);
    assert_eq!(display.last().unwrap().run_id, 2);
    assert_eq!(
        display
            .iter()
            .filter_map(|entry| entry.lufs_m.min)
            .reduce(f64::min),
        Some(0.0)
    );
    assert_eq!(
        display
            .iter()
            .filter_map(|entry| entry.lufs_m.max)
            .reduce(f64::max),
        Some(5.0)
    );
}

#[test]
fn decimation_keeps_recent_runs_separate_when_runs_outnumber_pixels() {
    let mut history = MeterHistory::with_config(20, 20, 20, 10, 100);
    for index in 0..6_u64 {
        history.push(
            11,
            1,
            index + 1,
            index + 1,
            (Some(index as i64), CaptureClockSource::ProjectTimeline),
            &point_value(index as f64),
            MeterHistoryAux::default(),
        );
    }
    let display = history.recent_decimated(MeterHistoryResolution::Hz10, 6, 3);
    assert_eq!(display.len(), 3);
    assert_eq!(
        display.iter().map(|entry| entry.run_id).collect::<Vec<_>>(),
        vec![4, 5, 6]
    );
    assert!(display.iter().all(|entry| entry.observation_count == 1));
    assert_eq!(display.first().unwrap().first_observed_frames, 4);
    assert_eq!(display.last().unwrap().last_observed_frames, 6);
}

#[test]
fn two_measurement_spans_do_not_aggregate_into_one_bucket() {
    // `generation` も `run_id` も session ごとに 1 から数え直す。別 layout / rate で engine を
    // 作り直した直後の行は、前の区間の最初の行と番号が同じになる。**区間が違えば別の測定である。**
    let mut history = MeterHistory::with_config(20, 20, 20, 10, 100);
    for (epoch, index) in [(7_u64, 0_u64), (7, 1), (8, 2), (8, 3)] {
        history.push(
            epoch,
            1,
            1,
            (index + 1) * 4_800,
            (
                Some(10_000 + ((index + 1) * 4_800) as i64),
                CaptureClockSource::ProjectTimeline,
            ),
            &point_value(-18.0),
            MeterHistoryAux::default(),
        );
    }
    let exact = history.recent(MeterHistoryResolution::Hz10, 8);
    assert_eq!(exact.len(), 4);
    assert_eq!(
        exact
            .iter()
            .map(|e| e.measurement_epoch)
            .collect::<Vec<_>>(),
        [7, 7, 8, 8],
        "each point keeps the span it was measured in"
    );

    // 1 Hz 層は 10 点で 1 バケットになる。区間をまたいだ 4 点が 1 つに畳まれたら、
    // 別 layout で測った値が 1 つの min/max/mean に混ざる。区間の境目でバケットが閉じる。
    let aggregated = history.recent(MeterHistoryResolution::Hz1, 8);
    assert_eq!(
        aggregated
            .iter()
            .map(|entry| entry.measurement_epoch)
            .collect::<Vec<_>>(),
        [7, 8],
        "the span boundary must close the bucket instead of folding both spans into one"
    );
}

/// Exact 5.1 support widens the internal clip counts to six product channels, making each entry
/// 360 B with bounded TIME counts/segment metadata. The 16-slot public ABI is deliberately not preallocated here. 3 tier はどれも
/// `VecDeque::with_capacity` で
/// **満杯分を engine 生成時に先に確保する**（`with_config`）ので、entry の 1 バイトは
/// 21,843 倍で効く。`hypha_surround_ingest_capacity_20260918.md` §3.1 が「history の
/// Nch 増分は 384 MiB の 4 領域モデルに入っていない」と書いたとおり、この量は
/// 取込容量の算定に入っていない。**数字を変える変更は、ここを測り直してから通す。**
///
/// 注: これは論理的な確保容量であり、OS が観測する RSS ではない（容量 §4）。
#[test]
fn the_preallocated_history_cost_is_measured_not_assumed() {
    assert_eq!(
        std::mem::size_of::<MeterHistoryEntry>(),
        360,
        "entry のサイズを変えたら取込容量の算定をやり直す"
    );
    // 容量 §17.4 の「Nch 化したときの増分」はこの 48 B を前提に算術している。
    assert_eq!(std::mem::size_of::<MeterHistoryRange>(), 48);

    let history = MeterHistory::new();
    // `with_capacity` の要求値そのままか（丸め上げがないか）を実測で確かめる。
    assert_eq!(history.exact.capacity(), HISTORY_10_HZ_CAPACITY + 1);
    assert_eq!(
        history.one_second.entries.capacity(),
        HISTORY_1_HZ_CAPACITY + 1
    );
    assert_eq!(
        history.ten_seconds.entries.capacity(),
        HISTORY_0_1_HZ_CAPACITY + 1
    );

    let entries = history.exact.capacity()
        + history.one_second.entries.capacity()
        + history.ten_seconds.entries.capacity();
    assert_eq!(entries, 21_843);
    assert_eq!(
        entries * std::mem::size_of::<MeterHistoryEntry>(),
        7_863_480,
        "MeterHistory 1 本あたり 7.50 MiB。engine 1 台はこれを 2 本持つ \
         (Meter Session plus legacy delta); V2 adds one lazy bounded history on first \
         qualified publication, outside the audio thread"
    );
}

#[test]
fn eight_hours_of_meter_clock_rolls_over_without_growing_the_reserved_tiers() {
    let mut meter = MeterHistory::new();
    let capacity = (
        meter.exact.capacity(),
        meter.one_second.entries.capacity(),
        meter.ten_seconds.entries.capacity(),
    );
    let observations = 8 * 60 * 60 * 10_u64;
    let current = point_value(-23.0);
    for observation in 1..=observations {
        meter.push(
            1,
            1,
            1,
            observation * 4_800,
            (None, CaptureClockSource::ProjectTimeline),
            &current,
            MeterHistoryAux {
                correlation: None,
                clip_event_count: clip_counts(0, 0),
            },
        );
    }
    assert_eq!(
        capacity,
        (
            meter.exact.capacity(),
            meter.one_second.entries.capacity(),
            meter.ten_seconds.entries.capacity()
        )
    );
    assert_eq!(meter.exact.len(), HISTORY_10_HZ_CAPACITY);
    assert_eq!(meter.one_second.entries.len(), HISTORY_1_HZ_CAPACITY);
    assert_eq!(meter.ten_seconds.entries.len(), 8 * 60 * 6);
    assert_eq!(
        meter.exact.back().unwrap().last_observed_frames,
        observations * 4_800
    );
    assert!(meter.exact.front().unwrap().first_observed_frames > 4_800);
}

#[test]
fn absolute_energy_and_peak_delta_arithmetic_use_valid_counts() {
    let mut absolute = MeterHistory::new();
    let mut delta = MeterHistory::new_delta();
    for (i, v) in [Some(-20.), None, Some(-26.)].into_iter().enumerate() {
        let result = MeasureResult {
            lufs_m: v,
            lufs_s: v,
            true_peak: v,
            psr: v,
            ..Default::default()
        };
        for h in [&mut absolute, &mut delta] {
            h.push(
                1,
                1,
                1,
                (i as u64 + 1) * 4800,
                (
                    Some((i as i64 + 1) * 4800),
                    CaptureClockSource::ProjectTimeline,
                ),
                &result,
                MeterHistoryAux::default(),
            );
        }
    }
    let a = absolute.recent_decimated(MeterHistoryResolution::Hz1, 10, 1)[0];
    let d = delta.recent_decimated(MeterHistoryResolution::Hz1, 10, 1)[0];
    let truth = 10. * ((10_f64.powf(-2.) + 10_f64.powf(-2.6)) / 2.).log10();
    assert!((a.lufs_m.mean.unwrap() - truth).abs() < 1e-12);
    assert_eq!(a.true_peak.mean, Some(-20.));
    assert_eq!(d.lufs_m.mean, Some(-23.));
    assert_eq!(d.true_peak.mean, Some(-23.));
    assert_eq!(a.psr.mean, Some(-23.));
    assert_eq!(a.valid_count, [2, 2, 2, 0, 2]);
}

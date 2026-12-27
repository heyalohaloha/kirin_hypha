use super::*;
#[test]
fn preserves_prior_columns_in_quote_aware_csv() {
    let original = "id,ordinal,reason\r\na,1,\"comma, \"\"quote\"\"\r\nnext\"\r\nb,2,\r\n";
    let next = append_records(original, |row| {
        if row.starts_with("id,") {
            "channel"
        } else if row.starts_with("a,") {
            "L"
        } else {
            "MONO"
        }
    });
    assert_eq!(
        next,
        "id,ordinal,reason,channel\r\na,1,\"comma, \"\"quote\"\"\r\nnext\",L\r\nb,2,,MONO\r\n"
    );
}
#[test]
fn channel_is_measurement_not_stimulus() {
    use self::Family::*;
    for name in [Sweep, Pink, Step, AttackRelease, Harmonics18] {
        assert_eq!(measured_channel(Cell::Single(name), 2, "gain"), "L");
        assert_eq!(measured_channel(Cell::Single(name), 1, "gain"), "MONO");
    }
    assert_eq!(measured_channel(Cell::Gain(34, -1200), 2, "gain"), "L");
    assert_eq!(
        measured_channel(Cell::Single(Loudness), 2, "loudness"),
        "LR_SUM"
    );
    assert_eq!(
        measured_channel(Cell::Single(TruePeak), 2, "true_peak"),
        "LR_MAX"
    );
    assert_eq!(measured_channel(Cell::Single(Mid), 2, "direct"), "MID");
    assert_eq!(measured_channel(Cell::Single(Side), 2, "capture_gain"), "L");
    assert_eq!(measured_channel(Cell::Single(Right), 0, "direct"), "");
}

#[test]
fn internal_channel_does_not_change_json_bytes() {
    use crate::measure_probe_signal::program::resolve_cell_for_layout;
    use std::num::NonZeroU64;
    let mut r = resolve_cell_for_layout(
        Cell::Gain(34, -1200),
        48000,
        NonZeroU64::new(7).unwrap(),
        91,
        0.,
        false,
    )
    .unwrap()
    .recipe;
    assert_eq!(r.captured_channels, 2);
    let before = serde_json::to_vec(&r).unwrap();
    r.captured_channels = 1;
    assert_eq!(before, serde_json::to_vec(&r).unwrap());
    assert!(!String::from_utf8(before)
        .unwrap()
        .contains("captured_channels"));
}
#[test]
fn all_measurement_channel_tokens_are_closed() {
    use self::Family::*;
    let allowed = [
        "", "L", "R", "MONO", "MID", "SIDE", "LR_SUM", "LR_MAX", "L-R", "M-S",
    ];
    for channels in 0..=3 {
        for cell in [
            Cell::Gain(34, -1200),
            Cell::Single(Loudness),
            Cell::Single(TruePeak),
            Cell::Single(Right),
            Cell::Single(Left),
            Cell::Single(Mid),
            Cell::Single(Side),
            Cell::Single(Cpu),
        ] {
            for metric in [
                "capture_gain",
                "gain",
                "loudness",
                "true_peak",
                "direct",
                "control",
            ] {
                assert!(allowed.contains(&measured_channel(cell, channels, metric)));
            }
        }
    }
}
#[test]
fn only_the_right_item_is_saved_as_the_right_channel() {
    use self::Family::*;
    for family in [
        Safety,
        Sync,
        Sweep,
        Pink,
        AttackRelease,
        Step,
        Burst,
        Harmonics18,
        Harmonics6,
        NoiseFloor,
        Thdn,
        Smpte,
        TwinTone,
        HarmonicSweep,
        Alias,
        Left,
        Right,
        Mid,
        Side,
        Loudness,
        TruePeak,
        TruePeakPair,
        Hardware,
        Cpu,
        LowHarmonics,
        LowModulation,
        LowStep,
    ] {
        assert_eq!(
            selected_channel(Cell::Single(family), 2) == "R",
            family == Right,
            "{family:?}"
        );
    }
    assert_eq!(selected_channel(Cell::Gain(34, -1200), 2), "L");
}

#[test]
#[ignore = "requires the pinned EBU v05 archive; separate live-stop readings for Tech 3342"]
fn stopped_lra_official_3342_remaining_complete_cases() {
    let archive = support::archive_path();
    assert_eq!(support::archive_sha256(&archive), support::ARCHIVE_SHA256);
    for (name, expected) in [
        ("seq-3342-2-16bit.wav", 5.0),
        ("seq-3342-3-16bit.wav", 20.0),
        ("seq-3342-4-16bit.wav", 15.0),
        ("seq-3341-7_seq-3342-5-24bit.wav", 5.0),
        ("seq-3341-2011-8_seq-3342-6-24bit-v02.wav", 15.0),
    ] {
        let (source_frames, held) = support::stopped_lra_case(&archive, name);
        assert!(source_frames > 0, "{name}: nonempty authenticated source");
        assert_eq!(
            held.session.active_frames, source_frames,
            "{name}: accepted"
        );
        assert_eq!(
            held.session.observed_frames, source_frames,
            "{name}: observed"
        );
        assert_eq!(
            held.summary_status,
            kirin_measure::meter_session::MeterSessionSummaryStatus::Complete,
            "{name}: no partially processed range can count as final LRA"
        );
        if held.pending_frames != 0 || held.processed_frames != source_frames {
            panic!(
                "{name}: no complete stop value (source={source_frames}, processed={}, pending={})",
                held.processed_frames, held.pending_frames
            );
        }
        let actual = held.session.summary.lra;
        println!("EBU_3342_STOP	{name}	{source_frames}	LRA={}	expected={expected:.1}	tolerance={LRA_TOLERANCE:.1}", support::fmt(actual));
        assert!(
            close(actual, expected, LRA_TOLERANCE),
            "{name}: stopped LRA {actual:?}"
        );
    }
}

#[test]
#[ignore = "requires the pinned EBU v05 archive; direct live-stop I, not host UI"]
fn stopped_integrated_official_path2_seven_cases() {
    use kirin_measure::meter_session::MeterSessionSummaryStatus;
    let archive = support::archive_path();
    assert_eq!(support::archive_sha256(&archive), support::ARCHIVE_SHA256);
    let cases = include_str!("../fixtures/path2_full22.tsv")
        .lines()
        .filter_map(|row| row.split_once("\tI\t"))
        .collect::<Vec<_>>();
    assert_eq!(cases.len(), 7, "all seven official Path 2 integrated rows");
    for (name, rest) in cases {
        let mut bounds = rest.split('\t').map(str::parse::<f64>);
        let lo = bounds.next().unwrap().unwrap();
        let hi = bounds.next().unwrap().unwrap();
        let (frames, held) = support::stopped_lra_case(&archive, name);
        assert!(frames > 0);
        assert_eq!(held.session.active_frames, frames, "{name}: complete input");
        assert_eq!(
            held.session.observed_frames, frames,
            "{name}: observed input"
        );
        assert_eq!(held.processed_frames, frames, "{name}: processed input");
        assert_eq!(held.pending_frames, 0, "{name}: no pending input");
        assert_eq!(
            held.summary_status,
            MeterSessionSummaryStatus::Complete,
            "{name}: complete"
        );
        assert!(
            held.session
                .summary
                .lufs_i
                .is_some_and(|i| i.is_finite() && (lo..=hi).contains(&i)),
            "{name}: I {:?} expected [{lo}, {hi}]",
            held.session.summary.lufs_i
        );
    }
}

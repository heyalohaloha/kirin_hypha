use super::*;

#[test]
fn psr_after_seek_never_reuses_previous_current_in_first_partial_frame() {
    let mut engine = engine();
    let req = request(u32::from(KIRIN_TARGET_PRE));
    let mut packet = KirinTimeSnapshotV2::default();
    let mut history = [KirinTimeHistoryEntryV2::default(); 16];
    let mut psr = [KirinTimeHistoryEntryV2::default(); 16];
    // Four seconds of a stereo continuous sinusoid make a real PSR observation.
    let frames = 192_000;
    let data: Vec<f64> = (0..frames)
        .flat_map(|i| {
            let v = 0.1 * (std::f64::consts::TAU * f64::from(i) / 48.0).sin();
            [v, v]
        })
        .collect();
    {
        let mut session = engine.meter_session.as_ref().unwrap().lock().unwrap();
        assert!(session.push_active_at(
            &data,
            MeterClockStart {
                position_samples: Some(4800),
                epoch: Some(1),
                source: CaptureClockSource::ProjectTimeline,
                ..Default::default()
            }
        ));
    }
    let poll = |engine: &mut KirinHyphaEngine,
                history: &mut [KirinTimeHistoryEntryV2],
                psr: &mut [KirinTimeHistoryEntryV2],
                packet: &mut KirinTimeSnapshotV2| unsafe {
        kirin_hypha_poll_time_snapshot_v2(
            engine,
            &req,
            history.as_mut_ptr(),
            history.len() as u32,
            psr.as_mut_ptr(),
            psr.len() as u32,
            packet,
        )
    };
    assert_eq!(
        poll(&mut engine, &mut history, &mut psr, &mut packet),
        KIRIN_SNAPSHOT_SUCCESS
    );
    assert_ne!(
        packet.psr.current.finite_mask & (1 << 3),
        0,
        "require valid old PSR before seek"
    );
    {
        let mut session = engine.meter_session.as_ref().unwrap().lock().unwrap();
        assert!(session.push_active_at(
            &[0.02; 20],
            MeterClockStart {
                position_samples: Some(960_000),
                epoch: Some(1),
                source: CaptureClockSource::ProjectTimeline,
                ..Default::default()
            }
        ));
    }
    assert_eq!(
        poll(&mut engine, &mut history, &mut psr, &mut packet),
        KIRIN_SNAPSHOT_SUCCESS
    );
    assert_eq!(packet.psr.current.finite_mask & (1 << 3), 0);
    assert!(
        packet.psr.current.values[3].is_nan(),
        "old PSR must not become a new current measurement"
    );
}

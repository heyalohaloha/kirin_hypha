use super::*;
use crate::measure_probe_gate::{HostFormat, PostMuteProof, Route, Transport, Wrapper};
use crate::measure_probe_signal::{Probe, ProbePlan};

const ROUTE: Route = Route {
    plan: 1,
    prepare_epoch: 2,
    exact_pair: 3,
};

fn table() -> ProbeTable {
    ProbePlan {
        rate_hz: 48_000,
        seed: 1,
        sync_peak_dbfs: None,
        probe: Probe::Sine {
            hz: 1000.0,
            frames: 65,
            peak_dbfs: -60.0,
        },
    }
    .build_offline()
    .unwrap()
}

#[test]
fn shipping_allowlist_keeps_pre_buffer_bit_exact_even_with_a_prepared_table() {
    let table = table();
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    assert!(stages.press(1, trial));
    let mut prepared = PreparedProbeWrite::prepare_offline(trial, &table).unwrap();
    let mut gate = ProbeGate::default();
    assert!(gate.press(1, ROUTE));
    let facts = BlockEvidence {
        host: HostFormat {
            host_id: 1,
            host_version: 2,
            wrapper: Wrapper::Au,
        },
        sample_rate: 48_000,
        frames: 4,
        transport: Transport::Stopped,
        recording: Some(false),
        offline: Some(false),
        bypass: Some(false),
        position: Some(1),
        callback_ns: Some(1),
        input_peak: Some(0.0),
        route: Some(ROUTE),
        post_muted: Some(PostMuteProof::from_cleared_output(ROUTE, 1, 48_000)),
    };
    let bits = [0x8000_0000, 0x7fc0_0001, 0x3e80_0000, 0x0000_0001];
    let mut left = bits.map(f32::from_bits);
    let mut right = left;
    assert_eq!(
        prepared.block(&mut stages, &mut gate, facts, &mut [&mut left, &mut right]),
        WriteResult::PassThrough(Withhold::StateUnknown)
    );
    assert_eq!(left.map(f32::to_bits), bits);
    assert_eq!(right.map(f32::to_bits), bits);
    assert_eq!(prepared.offset, 0);
    assert_eq!(
        stages.state(),
        StageState::Stopped(crate::measure_probe_stages::Trip::Withheld(
            Withhold::StateUnknown
        ))
    );
}

#[test]
fn deny_on_following_block_never_leaks_a_tail_or_advances_the_cursor() {
    let table = table();
    let stages = ProbeStages::prepare(ROUTE, -6000).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let mut prepared = PreparedProbeWrite::prepare_offline(trial, &table).unwrap();
    let mut original = [0.25f32; 32];
    assert_eq!(
        prepared.copy_authorized(Decision::MayEmit, &mut [&mut original], 32),
        WriteResult::Wrote {
            frames: 32,
            finished: false
        }
    );
    let mut next = [0.5f32; 32];
    assert_eq!(
        prepared.copy_authorized(
            Decision::PassThrough(Withhold::DawPlaying),
            &mut [&mut next],
            32
        ),
        WriteResult::PassThrough(Withhold::DawPlaying)
    );
    assert_eq!(prepared.offset, 32);
    assert_eq!(next, [0.5; 32]);
}

#[test]
fn the_offline_table_must_fit_the_authorized_stage_level() {
    let stages = ProbeStages::prepare(ROUTE, -7000).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let source = table();
    assert!(PreparedProbeWrite::prepare_offline(trial, &source).is_none());
}

#[test]
fn final_partial_block_leaves_host_suffix_bit_exact_in_both_channels() {
    let source = table();
    let stages = ProbeStages::prepare(ROUTE, -6000).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let mut prepared = PreparedProbeWrite::prepare_offline(trial, &source).unwrap();
    prepared.offset = source.samples().len() - 2;
    let left_bits = [0, 0, 0x8000_0000, 0x7fc0_0001];
    let right_bits = [0, 0, 0x0000_0001, 0xbf80_0000];
    let mut left = left_bits.map(f32::from_bits);
    let mut right = right_bits.map(f32::from_bits);
    assert_eq!(
        prepared.copy_authorized(Decision::MayEmit, &mut [&mut left, &mut right], 4),
        WriteResult::Wrote {
            frames: 2,
            finished: true
        }
    );
    let end = source.samples().len();
    assert_eq!(&left[..2], &source.samples()[end - 2..]);
    assert_eq!(&right[..2], &source.samples()[end - 2..]);
    assert_eq!(
        left[2..]
            .iter()
            .map(|sample| sample.to_bits())
            .collect::<Vec<_>>(),
        left_bits[2..]
    );
    assert_eq!(
        right[2..]
            .iter()
            .map(|sample| sample.to_bits())
            .collect::<Vec<_>>(),
        right_bits[2..]
    );
    assert_eq!(prepared.offset, end);
}

#[test]
fn test_signal_indicator_requires_emission_and_matching_stop_prevents_next_block() {
    let source = table();
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let mut writer = PreparedProbeWrite::prepare_offline(trial, &source).unwrap();
    let mut gate = ProbeGate::default();
    assert_eq!(writer.active_test_signal(&stages), None);
    assert!(stages.press(1, trial));
    assert!(gate.press(1, ROUTE));
    assert_eq!(writer.active_test_signal(&stages), None);

    let mut pilot = [0.0; 4];
    assert_eq!(
        writer.copy_authorized(Decision::MayEmit, &mut [&mut pilot], 4),
        WriteResult::Wrote {
            frames: 4,
            finished: false
        }
    );
    let shown = writer.active_test_signal(&stages).unwrap();
    assert_eq!(shown.trial, trial);
    assert!(shown.peak_linear > 0.0);
    assert!(!writer.stop_test_signal(
        &mut stages,
        &mut gate,
        Trial {
            ordinal: 2,
            ..trial
        }
    ));
    assert_eq!(writer.active_test_signal(&stages), Some(shown));
    assert!(writer.stop_test_signal(&mut stages, &mut gate, trial));
    assert_eq!(writer.active_test_signal(&stages), None);

    let facts = BlockEvidence {
        host: HostFormat {
            host_id: 1,
            host_version: 2,
            wrapper: Wrapper::Au,
        },
        sample_rate: 48_000,
        frames: 4,
        transport: Transport::Stopped,
        recording: Some(false),
        offline: Some(false),
        bypass: Some(false),
        position: Some(1),
        callback_ns: Some(1),
        input_peak: Some(0.0),
        route: Some(ROUTE),
        post_muted: None,
    };
    let mut ordinary = [0.25; 4];
    assert!(matches!(
        writer.block(&mut stages, &mut gate, facts, &mut [&mut ordinary]),
        WriteResult::PassThrough(_)
    ));
    assert_eq!(ordinary, [0.25; 4]);
    assert_eq!(writer.offset, 4);
    assert_eq!(writer.active_test_signal(&stages), None);
}

#[test]
fn test_signal_indicator_is_hidden_when_the_final_block_finishes() {
    let source = table();
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let mut writer = PreparedProbeWrite::prepare_offline(trial, &source).unwrap();
    assert!(stages.press(1, trial));
    let mut output = [0.0; 64];
    assert_eq!(
        writer.copy_authorized(Decision::MayEmit, &mut [&mut output], 64),
        WriteResult::Wrote {
            frames: 64,
            finished: false
        }
    );
    assert!(writer.active_test_signal(&stages).is_some());
    assert_eq!(
        writer.copy_authorized(Decision::MayEmit, &mut [&mut output], 64),
        WriteResult::Wrote {
            frames: 1,
            finished: true
        }
    );
    assert_eq!(writer.active_test_signal(&stages), None);
}

#[test]
fn stop_clicked_during_output_still_cancels_after_the_final_block() {
    use crate::measure_probe_stages::{Trip, VerdictEvidence};
    let source = table();
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let mut writer = PreparedProbeWrite::prepare_offline(trial, &source).unwrap();
    let mut gate = ProbeGate::default();
    assert!(stages.press(1, trial));
    assert!(gate.press(1, ROUTE));
    assert!(!writer.stop_test_signal(&mut stages, &mut gate, trial));

    let mut block = [0.0; 64];
    writer.copy_authorized(Decision::MayEmit, &mut [&mut block], 64);
    let requested = writer.active_test_signal(&stages).unwrap().trial;
    writer.copy_authorized(Decision::MayEmit, &mut [&mut block], 64);
    assert!(gate.finish_exact(trial.route));
    assert!(writer.active_test_signal(&stages).is_none());

    // The old writer can cancel its own verdict but not stop a different
    // route which is already owned by another writer.
    let next_route = Route {
        prepare_epoch: ROUTE.prepare_epoch + 1,
        ..ROUTE
    };
    assert!(gate.press(2, next_route));
    assert!(writer.stop_test_signal(&mut stages, &mut gate, requested));
    assert_eq!(stages.state(), StageState::Stopped(Trip::Interrupted));
    assert!(!writer.conclude_observed_trial(
        &mut stages,
        &mut gate,
        VerdictEvidence {
            trial,
            reached_exact_post: Some(true),
            heard_by_other_instance: Some(false),
            peak_gain_db: Some(0.0),
        },
    ));
    assert!(gate.finish_exact(next_route));
    assert!(!writer.stop_test_signal(&mut stages, &mut gate, requested));
}

#[test]
fn stale_stop_from_a_previous_preparation_cannot_interrupt_same_route() {
    let source = table();
    let mut first = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(old_trial) = first.state() else {
        panic!("missing first stage")
    };
    assert!(first.press(1, old_trial));
    let mut old_writer = PreparedProbeWrite::prepare_offline(old_trial, &source).unwrap();
    old_writer.copy_authorized(Decision::MayEmit, &mut [&mut [0.0; 4]], 4);
    let stale_stop = old_writer.active_test_signal(&first).unwrap().trial;

    let mut next = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(current) = next.state() else {
        panic!("missing new stage")
    };
    assert_eq!(
        (old_trial.route, old_trial.ordinal),
        (current.route, current.ordinal)
    );
    assert_ne!(old_trial, current);
    assert!(next.press(1, current));
    let mut writer = PreparedProbeWrite::prepare_offline(current, &source).unwrap();
    writer.copy_authorized(Decision::MayEmit, &mut [&mut [0.0; 4]], 4);
    let mut gate = ProbeGate::default();
    assert!(gate.press(1, ROUTE));
    assert!(!writer.stop_test_signal(&mut next, &mut gate, stale_stop));
    assert!(!old_writer.stop_test_signal(&mut next, &mut gate, stale_stop));
    assert_eq!(writer.active_test_signal(&next).unwrap().trial, current);
    assert!(writer.stop_test_signal(&mut next, &mut gate, current));
    assert!(writer.active_test_signal(&next).is_none());
}

#[test]
fn display_snapshot_expires_without_a_callback_or_on_clock_reversal() {
    let source = table();
    let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let mut writer = PreparedProbeWrite::prepare_offline(trial, &source).unwrap();
    let mut gate = ProbeGate::default();
    assert!(gate.press(1, ROUTE));
    assert!(stages.press(1, trial));
    let now = 200_000_000;
    assert!(writer.snapshot_for_block(&stages, Some(now), 4).is_none());
    writer.copy_authorized(Decision::MayEmit, &mut [&mut [0.0; 4]], 4);
    assert!(writer.snapshot_for_block(&stages, None, 4).is_none());
    writer.snapshot = writer.snapshot_for_block(&stages, Some(now), 4);
    let snapshot = writer.test_signal_snapshot(&stages).unwrap();
    assert!(snapshot.at(now - 1).is_none());
    assert_eq!(snapshot.at(now).unwrap().trial, trial);
    assert!(snapshot.at(now + 100_000_000).is_some());
    assert!(snapshot.at(now + 100_000_001).is_none());
    assert!(writer.stop_test_signal(&mut stages, &mut gate, trial));
    assert!(writer.test_signal_snapshot(&stages).is_none());
}

#[test]
fn positive_verdict_waits_for_full_write_but_confirmed_early_leak_stops() {
    use crate::measure_probe_stages::Trip;
    let source = table();
    for early_leak in [false, true] {
        let mut stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
        let StageState::AwaitingPress(trial) = stages.state() else {
            panic!("missing stage")
        };
        let mut writer = PreparedProbeWrite::prepare_offline(trial, &source).unwrap();
        let mut gate = ProbeGate::default();
        assert!(gate.press(1, ROUTE));
        assert!(stages.press(1, trial));
        let mut observation = VerdictEvidence {
            trial,
            reached_exact_post: Some(true),
            heard_by_other_instance: Some(false),
            peak_gain_db: Some(0.0),
        };
        assert!(!writer.conclude_observed_trial(&mut stages, &mut gate, observation));
        writer.copy_authorized(Decision::MayEmit, &mut [&mut [0.0; 4]], 4);
        assert!(!writer.conclude_observed_trial(&mut stages, &mut gate, observation));
        if early_leak {
            observation.heard_by_other_instance = Some(true);
            assert!(writer.conclude_observed_trial(&mut stages, &mut gate, observation));
            assert_eq!(stages.state(), StageState::Stopped(Trip::Leak));
            assert!(writer.active_test_signal(&stages).is_none());
            continue;
        }
        assert!(matches!(stages.state(), StageState::Checking(_)));
        let remaining = source.samples().len() - 4;
        let mut output = vec![0.0; remaining];
        assert_eq!(
            writer.copy_authorized(Decision::MayEmit, &mut [&mut output], remaining as u32),
            WriteResult::Wrote {
                frames: remaining as u32,
                finished: true
            }
        );
        assert!(writer.conclude_observed_trial(&mut stages, &mut gate, observation));
        assert!(matches!(stages.state(), StageState::AwaitingPress(next) if next.ordinal == 2));
        assert!(writer.active_test_signal(&stages).is_none());
    }
}

#[test]
fn test_signal_readout_uses_written_peak_dbfs_and_exact_stop_identity() {
    let stages = ProbeStages::prepare(ROUTE, -1800).unwrap();
    let StageState::AwaitingPress(trial) = stages.state() else {
        panic!("missing stage")
    };
    let snapshot = |peak_linear| TestSignalSnapshot {
        active: ActiveTestSignal { trial, peak_linear },
        observed_ns: 200,
        valid_for_ns: 100,
    };

    let readout = snapshot(0.001).readout_at(250).unwrap();
    assert_eq!(readout.stop_trial, trial);
    assert!((readout.emitted_peak_dbfs.unwrap() - (-60.0)).abs() < 0.0001);
    let silent = snapshot(0.0).readout_at(250).unwrap();
    assert_eq!(silent.stop_trial, trial);
    assert_eq!(silent.emitted_peak_dbfs, None);
    assert!(snapshot(0.001).readout_at(301).is_none());
}

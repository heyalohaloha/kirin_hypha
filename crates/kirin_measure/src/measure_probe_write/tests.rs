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
        StageState::Stopped(crate::measure_probe_stages::Trip::Interrupted)
    );
}

#[test]
fn deny_on_following_block_never_leaks_a_tail_or_advances_the_cursor() {
    let table = table();
    let trial = Trial {
        route: ROUTE,
        ordinal: 1,
        peak_cdbfs: -6000,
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
    let trial = Trial {
        route: ROUTE,
        ordinal: 1,
        peak_cdbfs: -7000,
    };
    let source = table();
    assert!(PreparedProbeWrite::prepare_offline(trial, &source).is_none());
}

#[test]
fn final_partial_block_leaves_host_suffix_bit_exact_in_both_channels() {
    let source = table();
    let trial = Trial {
        route: ROUTE,
        ordinal: 1,
        peak_cdbfs: -6000,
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

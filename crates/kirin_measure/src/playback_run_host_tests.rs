use super::*;

fn clock(playing: bool, pos: Option<i64>) -> HostBlock {
    HostBlock {
        playing: Some(playing),
        position: pos,
        frames: 64,
        sample_rate: 48_000,
        offline: false,
        loop_points: None,
    }
}
fn changes(clock: &mut HostPlaybackEdges, b: HostBlock) -> Vec<Change> {
    clock
        .update(b)
        .as_slice()
        .iter()
        .map(|e| e.change)
        .collect()
}
fn armed() -> HostPlaybackEdges {
    let mut c = HostPlaybackEdges::default();
    assert!(changes(&mut c, clock(false, None)).is_empty());
    c
}

#[test]
fn host_stop_and_restart_are_distinct() {
    let mut c = armed();
    assert_eq!(
        changes(&mut c, clock(true, Some(320))),
        [Change::Start(48_000)]
    );
    assert!(changes(&mut c, clock(true, Some(384))).is_empty());
    assert_eq!(changes(&mut c, clock(false, None)), [Change::Stop]);
    assert_eq!(
        changes(&mut c, clock(true, Some(-20))),
        [Change::Start(48_000)]
    );
}

#[test]
fn host_seek_is_not_elapsed_input_time() {
    let mut c = armed();
    changes(&mut c, clock(true, Some(64)));
    assert_eq!(changes(&mut c, clock(true, Some(192))), [Change::Seek]);
    assert_eq!(
        changes(
            &mut c,
            HostBlock {
                sample_rate: 44_100,
                ..clock(true, Some(256))
            }
        ),
        [Change::Rate(44_100)]
    );
}

#[test]
fn host_loop_requires_confirmed_wrap() {
    let mut c = armed();
    changes(&mut c, clock(true, Some(192)));
    let loop_points = Some((64, 256));
    assert_eq!(
        changes(
            &mut c,
            HostBlock {
                loop_points,
                ..clock(true, Some(64))
            }
        ),
        [Change::Loop]
    );
    assert_eq!(
        changes(
            &mut c,
            HostBlock {
                loop_points,
                ..clock(true, Some(96))
            }
        ),
        [Change::Seek]
    );
}

#[test]
fn host_offline_does_not_replay_live_run() {
    let mut c = armed();
    changes(&mut c, clock(true, Some(64)));
    assert_eq!(
        changes(
            &mut c,
            HostBlock {
                offline: true,
                ..clock(true, Some(128))
            }
        ),
        [Change::Missing, Change::Stop]
    );
    assert!(changes(&mut c, clock(true, Some(192))).is_empty());
}

#[test]
fn host_without_position_does_not_invent_continuity() {
    let mut c = armed();
    assert!(changes(&mut c, clock(true, None)).is_empty());
    assert!(changes(&mut c, clock(true, Some(64))).is_empty());
    changes(&mut c, clock(false, None));
    changes(&mut c, clock(true, Some(64)));
    assert_eq!(
        changes(&mut c, clock(true, None)),
        [Change::Missing, Change::Stop]
    );
}

#[test]
fn host_playback_meter_uses_input_coordinates_not_host_positions() {
    let mut meter = HostPlaybackMeter::new(3, 5, ChannelLayout::mono());
    let mut runs = Vec::new();
    let mut consume = |first, playing, position| {
        meter.consume(first, &[0.2; 64], clock(playing, position), |run| {
            runs.push(run)
        })
    };
    consume(0, false, None).unwrap();
    consume(64, true, Some(-900)).unwrap();
    consume(128, true, Some(-836)).unwrap();
    assert!(consume(128, false, None).is_err()); // replay must not stop the next block
    consume(192, true, Some(-772)).unwrap();
    consume(256, true, Some(200)).unwrap(); // seek starts another run at input frame 256
    consume(320, false, None).unwrap();
    assert_eq!(
        runs.iter()
            .map(|r| (r.id.seq, r.begin, r.end))
            .collect::<Vec<_>>(),
        [(1, 64, 256), (2, 256, 320)]
    );
    assert!(runs.iter().all(|r| !r.incomplete));
}

#[test]
fn first_playing_callback_starts_only_an_incomplete_run_until_a_known_boundary() {
    let mut meter = HostPlaybackMeter::new(3, 5, ChannelLayout::mono());
    let mut runs = Vec::new();
    let mut consume = |first, playing, pos| {
        let pcm = [0.2; 64];
        let mut block = clock(playing, pos);
        block.frames = if playing { 64 } else { 0 };
        meter.consume(first, &pcm[..block.frames], block, |run| runs.push(run))
    };
    consume(0, true, Some(100)).unwrap();
    consume(64, true, Some(164)).unwrap();
    consume(128, false, None).unwrap();
    consume(128, true, Some(0)).unwrap();
    consume(192, false, None).unwrap();
    assert_eq!(
        runs.iter()
            .map(|r| (r.begin, r.end, r.incomplete))
            .collect::<Vec<_>>(),
        [(0, 128, true), (128, 192, false)]
    );
    assert_eq!(runs[0].true_peak, None);
}

#[test]
fn host_playback_meter_does_not_measure_through_lost_transport_or_offline() {
    let mut meter = HostPlaybackMeter::new(3, 5, ChannelLayout::mono());
    let mut runs = Vec::new();
    let mut consume = |first, block| meter.consume(first, &[0.2; 64], block, |run| runs.push(run));
    consume(0, clock(false, None)).unwrap();
    consume(64, clock(true, Some(100))).unwrap();
    consume(
        128,
        HostBlock {
            offline: true,
            ..clock(true, Some(164))
        },
    )
    .unwrap();
    consume(192, clock(true, None)).unwrap();
    consume(256, clock(true, Some(900))).unwrap();
    assert_eq!(runs.len(), 1);
    assert!(runs[0].incomplete);
    assert_eq!(runs[0].true_peak, None);
}

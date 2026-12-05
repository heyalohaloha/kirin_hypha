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

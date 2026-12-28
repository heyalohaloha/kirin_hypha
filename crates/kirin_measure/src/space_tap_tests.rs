use super::*;

fn ramp(frames: usize) -> Vec<f64> {
    (0..frames).flat_map(|i| [i as f64, -(i as f64)]).collect()
}

fn taken(tap: &SpaceTap) -> Option<Vec<[f32; 2]>> {
    let mut out = [[0.0; 2]; MAX_POINTS];
    tap.take(&mut out)
        .map(|(count, _, _)| out[..count].to_vec())
}

const PAIR: Option<(usize, usize)> = Some((0, 1));

#[test]
fn nothing_is_kept_until_it_is_wanted_and_a_release_frees_it() {
    let tap = SpaceTap::default();
    let now = Instant::now();
    tap.push(&ramp(9_600), 2, PAIR, 48_000, now);
    assert_eq!(taken(&tap), None);
    assert_eq!(tap.ring().pairs.capacity(), 0, "nothing was even allocated");
    tap.set_wanted(true);
    tap.push(&ramp(9_600), 2, PAIR, 48_000, now);
    assert!(taken(&tap).is_some());
    tap.set_wanted(false);
    assert_eq!(taken(&tap), None);
    assert_eq!(tap.ring().pairs.capacity(), 0);
}

#[test]
fn the_window_is_the_newest_80_ms_evenly_spaced_oldest_first() {
    let tap = SpaceTap::default();
    tap.set_wanted(true);
    let now = Instant::now();
    // Short pieces first: no picture before 80 ms has arrived.
    let all = ramp(10_000);
    let mut fed = 0;
    for piece in all.chunks(2 * 700) {
        tap.push(piece, 2, PAIR, 48_000, now);
        fed += piece.len() / 2;
        assert_eq!(tap.newest().is_some(), fed >= 3_840, "{fed}");
    }
    let points = taken(&tap).unwrap();
    assert_eq!(points.len(), 1024);
    for (index, point) in points.iter().enumerate() {
        let frame = (10_000 - 3_840 + index * 3_840 / 1024) as f32;
        assert_eq!(*point, [frame, -frame], "{index}");
    }
    // A low rate has fewer frames than the limit: every one of them, once.
    let tap = SpaceTap::default();
    tap.set_wanted(true);
    tap.push(&ramp(2_000), 2, PAIR, 8_000, now);
    let points = taken(&tap).unwrap();
    assert_eq!(points.len(), 640);
    assert_eq!(points[0][0], 1_360.0);
    assert_eq!(points[639][0], 1_999.0);
}

#[test]
fn a_gap_another_layout_and_the_channel_order_are_respected() {
    let tap = SpaceTap::default();
    tap.set_wanted(true);
    let now = Instant::now();
    tap.push(&ramp(4_000), 2, PAIR, 48_000, now);
    tap.clear();
    assert_eq!(taken(&tap), None);
    tap.push(&ramp(4_000), 2, Some((1, 0)), 48_000, now);
    let first = taken(&tap).unwrap()[0];
    assert!(
        first[0] < 0.0 && first[1] > 0.0,
        "left is where the layout says"
    );
    tap.push(&ramp(4_000), 1, None, 48_000, now);
    assert_eq!(taken(&tap), None, "mono");
    tap.push(&[0.5; 6 * 4_000], 6, None, 48_000, now);
    assert_eq!(taken(&tap), None, "5.1");
}

use super::*;

#[test]
fn the_last_accepted_cycle_uses_actual_carrier_and_native_sample_pairs() {
    let source = (0..65_536)
        .map(|i| {
            (0.125 * (2. * std::f64::consts::PI * 999.755_859_375 * f64::from(i) / 48_000.).sin())
                as f32
        })
        .collect::<Vec<_>>();
    let linear = paired(&source, &source, 48_000, 999.755_859_375).unwrap();
    assert_eq!(linear.len(), 49);
    assert!(linear.iter().all(|r| r[1] == r[2]));
    let modified = source
        .iter()
        .map(|&x| if x > 0. { x * 0.4 } else { x })
        .collect::<Vec<_>>();
    let shape = paired(&source, &modified, 48_000, 999.755_859_375).unwrap();
    assert!(shape.iter().any(|&[_, a, b]| a > 0.1 && b < 0.05));
    assert!(shape.iter().any(|&[_, a, b]| a < -0.1 && b == a));
    assert!(paired(&source, &modified[..100], 48_000, 999.755_859_375).is_none());
    assert!(rows(Preview::Wave(shape.clone()), 28, 1, 2, 3).is_empty());
    let wire = rows(Preview::Wave(shape), 27, 1, 2, 3);
    assert_eq!(wire.len(), 1);
    assert_eq!((wire[0].ordinal, wire[0].plan_id, wire[0].trial), (1, 2, 3));
    assert_eq!(wire[0].axis, "sample");
}

#[test]
fn saved_bands_keep_direct_and_reverberating_windows_separate() {
    let curves = rows(
        Preview::Decay(vec![
            (5.3, vec![(1000., Some(-1.38))], true),
            (26.7, vec![(1000., None)], false),
        ]),
        23,
        4,
        5,
        6,
    );
    assert_eq!(
        (&*curves[0].band, curves[0].row),
        ("DIRECT SOUND", Some(5.3))
    );
    assert_eq!((&*curves[1].band, curves[1].row), ("WATERFALL", Some(26.7)));
    assert_eq!(curves[0].bins[0].post, Some(-1.38));
    assert_eq!(curves[1].bins[0].post, None);
}

use super::*;

fn step(ms: f64, fell: bool) -> StepTiming {
    let at = |ms| Time {
        first_ms: ms,
        last_ms: ms,
        below: false,
    };
    ([at(ms), at(2. * ms)], true, fell)
}

#[test]
fn a_direction_needs_all_three_takes() {
    let a = step(50., true);
    assert_eq!(complete_direction([Some(a); 3]), Some([a; 3]));
    assert_eq!(complete_direction([Some(a), None, Some(a)]), None);
}

#[test]
fn one_readable_direction_stays_and_the_other_is_marked_missing() {
    let attack = step(50., true);
    let release = step(100., false);
    let only_attack = combine(Some([attack; 3]), None, None).unwrap();
    assert_eq!(only_attack.missing, 2);
    assert_eq!(only_attack.crossings[0], [50., 100., 0., 0.]);
    assert_eq!(only_attack.shape, 1);
    let only_release = combine(None, Some([release; 3]), None).unwrap();
    assert_eq!(only_release.missing, 1);
    assert_eq!(only_release.crossings[0], [0., 0., 100., 200.]);
    assert_eq!(only_release.shape, 2);
    let both = combine(Some([attack; 3]), Some([release; 3]), None).unwrap();
    assert_eq!((both.missing, both.below, both.shape), (0, 0, 3));
    assert!(combine(None, None, None).is_none());
}

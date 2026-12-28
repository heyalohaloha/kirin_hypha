use super::*;
fn point(level: i16, varying: bool) -> ResultPoint {
    let x = f64::from(level);
    let mut p = ResultPoint {
        kind: 12,
        peak: x,
        measured_input: x,
        value: -0.75 * (x + 18.).max(0.),
        ..Default::default()
    };
    if varying {
        p.levels[2][4] = 1.;
    }
    p
}
#[test]
fn probe_rows_are_joined_once_within_one_journey_not_across_runs() {
    for (low, step) in [(-42, 6), (-36, 3)] {
        for mode in 0..6 {
            let mut j = Compressor::default();
            for x in (low..0).step_by(step) {
                if mode == 1 && x == -12 {
                    continue;
                }
                if mode == 2 && x == -12 {
                    j.accept(&mut point(x, false));
                }
                j.accept(&mut point(x, mode == 3 && x == -12));
            }
            if mode == 4 {
                j = Compressor::default();
            }
            let mut tail = point(0, mode == 5);
            j.accept(&mut tail);
            assert_eq!(tail.levels[1][4], if mode == 0 { 3. } else { 1. });
            let mut duplicate = point(0, false);
            j.accept(&mut duplicate);
            assert_eq!(duplicate.levels[1][4], 0.);
            let mut t = ResultPoint {
                kind: 21,
                ..Default::default()
            };
            t.levels[1][4] = 3.;
            j.accept(&mut t);
            assert_eq!(t.levels[1][4], if mode == 0 { 7. } else { 3. });
            // The opposite gain direction never takes the compressor names.
            t.levels[1][4] = f64::from(compressor::NOT_COMPRESSING);
            j.accept(&mut t);
            assert_eq!(t.levels[1][4], f64::from(compressor::NOT_COMPRESSING));
        }
    }
}

#[test]
fn near_static_contributes_to_reference_fit_but_an_unavailable_step_does_not() {
    for (low, spacing) in [(-42, 6), (-36, 3)] {
        for mode in [0, 1, 2] {
            let mut j = Compressor::default();
            let mut final_point = point(0, false);
            for level in (low..0).step_by(spacing) {
                let mut p = point(level, false);
                p.qualifier = 4;
                if level == -12 && mode != 0 {
                    p.qualifier |= 1;
                    if mode == 2 {
                        p.kind = 18;
                        p.qualifier = 3;
                    }
                }
                j.accept(&mut p);
            }
            final_point.qualifier = 4;
            j.accept(&mut final_point);
            assert_eq!(j.fitted, mode != 2);
            assert_eq!(final_point.qualifier & 2 != 0, mode == 1);
        }
    }
}

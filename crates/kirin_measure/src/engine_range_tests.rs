//! LRA を出す時期と、高い率の True Peak の予測（N1838・N1856）。

use super::*;

#[test]
fn lra_requires_a_complete_above_gate_distribution_before_showing_zero() {
    let mut observations = 0;
    for rate in [44_100u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for amp in [0.0_f64, 0.00001, 0.1] {
            for role_scale in [1.0_f64, 0.5] {
                let mut engine = MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap();
                let mut last = 0usize;
                for tenth_sec in [0usize, 1, 4, 10, 29, 30, 31, 40, 60] {
                    let end = rate as usize * tenth_sec / 10;
                    let mut samples = Vec::with_capacity((end - last) * 2);
                    for n in last..end {
                        let v = amp
                            * role_scale
                            * (std::f64::consts::TAU * 1000.0 * n as f64 / rate as f64).sin();
                        samples.extend_from_slice(&[v, v]);
                    }
                    if !samples.is_empty() {
                        engine.push(&samples);
                    }
                    last = end;
                    let qualified = amp == 0.1 && tenth_sec >= 30;
                    // First gate is exactly 3 s, not the integrated 400-ms gate.
                    for value in [engine.finalize().lra, engine.cached_session_summary().lra] {
                        assert_eq!(
                            value.is_some(),
                            qualified,
                            "{rate} {amp} {role_scale} {tenth_sec}"
                        );
                        if let Some(value) = value {
                            assert!(value.abs() <= 0.01);
                        }
                    }
                    observations += 1;
                }
                engine.reset();
                assert_eq!(engine.finalize().lra, None);
                assert_eq!(engine.cached_session_summary().lra, None);
            }
        }
    }
    assert_eq!(observations, 324);
}

#[test]
fn record_lra_visibility_is_sixty_seconds_since_this_reset_not_lifetime_frames() {
    let mut engine = MeasureEngine::new(8000, ChannelLayout::stereo()).unwrap();
    engine.ebu_frames = 8000 * 20;
    assert_eq!(engine.lra_for_record_display(Some(0.0)), None);
    engine.ebu_frames = 8000 * 599 / 10;
    assert_eq!(engine.lra_for_record_display(Some(3.5)), None);
    engine.ebu_frames = 8000 * 601 / 10;
    assert_eq!(engine.lra_for_record_display(Some(3.5)), Some(3.5));
    assert_eq!(engine.lra_for_record_display(None), None);
    engine.reset();
    assert_eq!(engine.lra_for_record_display(Some(3.5)), None);
    engine.ebu_frames += 8000 * 60;
    assert_eq!(engine.lra_for_record_display(Some(0.0)), Some(0.0));
}

#[test]
fn n1856_r3_native_prediction_by_two_bands() {
    let mut a_fail = 0;
    let mut b_fail = 0;
    for rate in [88_200, 96_000, 176_400, 192_000] {
        for (name, ratio, phase, ideal, design, lower, upper) in [
            (
                "eighth",
                0.125,
                0.37,
                -6.022837800445736,
                -6.0210791505159476,
                -6.069284519588147,
                -6.0138412633498355,
            ),
            (
                "quarter",
                0.25,
                std::f64::consts::FRAC_PI_4,
                -6.020599913279624,
                -6.053841985744897,
                -6.227363198857262,
                -5.982357840814352,
            ),
            (
                "quarter_low_phase",
                0.25,
                0.2,
                -6.182874249718596,
                -6.1954883299003285,
                -6.206735206573722,
                -6.002985833097892,
            ),
            (
                "three_eighth",
                0.375,
                0.2,
                -6.020657786848108,
                -6.1174804018389555,
                -6.504725312337382,
                -5.918777298288777,
            ),
            (
                "seven_sixteenth",
                0.4375,
                0.1,
                -6.020614381647644,
                -6.064101937491228,
                -6.59227446442744,
                -5.972112357436041,
            ),
            (
                "31_64",
                0.484375,
                0.03,
                -6.020729208992471,
                -6.024509150055049,
                -6.673684811677736,
                -6.011819972217046,
            ),
            (
                "one_16",
                0.0625,
                0.9,
                -6.021771903149947,
                -6.025271748346405,
                -6.039568599297351,
                -6.012100068083166,
            ),
            (
                "five_32",
                0.15625,
                0.4,
                -6.020831409096013,
                -6.020831409096013,
                -6.091168709916361,
                -6.015599913279624,
            ),
            (
                "nine_32",
                0.28125,
                0.2,
                -6.020657786848108,
                -6.020657786848108,
                -6.23925485144371,
                -6.015599913279624,
            ),
            (
                "15_32",
                0.46875,
                0.39,
                -6.02063155185352,
                -6.02063155185352,
                -6.628034078829913,
                -6.015599913279624,
            ),
        ] {
            let mut e = MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap();
            let hop = rate as usize / 10;
            let mut last = None;
            for b in 0..41 {
                let input: Vec<_> = (0..hop)
                    .flat_map(|i| {
                        let j = b * hop + i;
                        let window = (j as f64 / (rate as f64 * 0.1)).min(1.);
                        let x =
                            0.5 * window * (std::f64::consts::TAU * ratio * j as f64 + phase).sin();
                        [x, x]
                    })
                    .collect();
                last = e.push(&input);
            }
            let got = last.unwrap().true_peak.unwrap();
            println!(
                "N1856R3\t{rate}\t{name}\t{ratio}\t{ideal}\t{design}\t{got}\t{lower}\t{upper}"
            );
            if ratio <= 0.45 {
                let (reference, tol) = if ratio <= 0.25 {
                    (ideal, 0.05)
                } else {
                    (design, 0.005)
                };
                if (got - reference).abs() > tol {
                    a_fail += 1;
                }
                if got < lower || got > upper {
                    b_fail += 1;
                }
            }
        }
    }
    assert_eq!(a_fail, 0, "N1856R3 design/ideal band tolerance");
    assert_eq!(b_fail, 0, "N1856R3 geometric + designed response bound");
}

/// 大きい音が切れて 3 秒たつ所で、True Peak が補間の尾だけの窓から PSR を出さない。
#[test]
fn psr_is_withdrawn_when_only_the_interpolator_tail_remains_in_its_window() {
    let (mut lowest, mut late) = (f64::INFINITY, 0);
    for rate in [44_100u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let ms = rate as usize / 1000;
        for offset in [0usize, 1, 5, 11, 23, ms - 1] {
            let cut = rate as usize * 4 + offset;
            let mut engine = MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap();
            let mut at = 0;
            while at < cut + rate as usize * 4 {
                let input: Vec<f64> = (at..at + ms)
                    .flat_map(|n| {
                        let t = n as f64 / f64::from(rate);
                        let v = if n < cut {
                            0.5 * (std::f64::consts::TAU * 1000.0 * t).sin()
                        } else {
                            0.0
                        };
                        [v, v]
                    })
                    .collect();
                engine.push(&input);
                at += ms;
                if let Some(psr) = engine.compute().psr {
                    lowest = lowest.min(psr);
                    // 窓は 100 ms までの区切りで進むので、3 秒の後に 101 ms まで許す。
                    if at > cut + rate as usize * 3 + 101 * ms {
                        late += 1;
                    }
                }
            }
        }
    }
    println!("PSR_TAIL lowest={lowest} late={late}");
    assert!(lowest > -20.0, "lowest PSR {lowest}");
    assert_eq!(late, 0);
}

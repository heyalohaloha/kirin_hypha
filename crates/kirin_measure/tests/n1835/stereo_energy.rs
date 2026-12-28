//! Finite content-meter witness. Original covariance oracle remains separate.
use super::stereo::transfer;
use kirin_measure::{
    channel_layout::{ChannelLayout, LayoutId},
    mono_sum::MonoSumAnalyzer,
    stereo_meter::{BalanceState, StereoMeter},
};
use rustfft::num_complex::Complex64 as C;
use std::{
    env,
    f64::consts::TAU,
    fs,
    io::{BufRead, BufReader, Write},
};
#[test]
#[ignore = "explicit N1831 finite content-meter adapter; supervisor native only"]
fn n1835_stereo_energy_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let case = env::var("KIRIN_N1835_RECIPE").unwrap();
    let hz: f64 = env::var("KIRIN_N1835_HZ").unwrap().parse().unwrap();
    let context = env::var("KIRIN_N1835_CONTEXT").unwrap();
    let o = match context.as_str() {
        "same_source" => [C::new(1., 0.), C::new(1., 0.)],
        "uncorrelated" => [C::new(1., 0.), C::new(0., 1.)],
        "opposite_source" => [C::new(1., 0.), C::new(-1., 0.)],
        "L_input_only" => [C::new(1., 0.), C::new(0., 0.)],
        "R_input_only" => [C::new(0., 0.), C::new(1., 0.)],
        _ => panic!("Context"),
    };
    let h = transfer(&case, f64::from(rate), hz);
    let p = h.map(|r| (r[0] * o[0] + r[1] * o[1]) * 0.1);
    // Exact cancellation in a synthetic algebraic channel is not a tiny floating-point input.
    let p = p.map(|z| if z.norm() < 1e-14 { C::new(0., 0.) } else { z });
    let n = rate as usize / 10;
    let mut meter = StereoMeter::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
    let mut mono = MonoSumAnalyzer::new(rate, n).unwrap();
    let mut first = None;
    let mut samples = Vec::with_capacity(n * 2);
    for chunk in 0..30 {
        samples.clear();
        for i in chunk * n..(chunk + 1) * n {
            let z = C::from_polar(1., TAU * hz * i as f64 / f64::from(rate));
            samples.extend([(p[0] * z).re, (p[1] * z).re]);
        }
        if chunk == 0 {
            first = mono.analyze(&samples);
        }
        assert!(meter.push_observation(&samples));
    }
    let snap = meter.snapshot();
    let mono = first.unwrap();
    let balance_state = match snap.balance_state {
        BalanceState::Numeric => "numeric",
        BalanceState::LeftOnly => "left_only",
        BalanceState::RightOnly => "right_only",
        BalanceState::Unavailable => "unavailable",
    };
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\tcase\thz\tcontext\tmetric\tprior_truth\tfinite_expected\tactual\tstatus"
    )
    .unwrap();
    let mut count = 0;
    let mut bad = 0;
    for row in BufReader::new(
        fs::File::open(env::var_os("KIRIN_N1835_STEREO_ENERGY_TSV").unwrap()).unwrap(),
    )
    .lines()
    .skip(1)
    {
        let row = row.unwrap();
        let c: Vec<_> = row.split('\t').collect();
        assert_eq!(c.len(), 12);
        if c[0].parse::<u32>().unwrap() != rate
            || c[1] != case
            || c[2].parse::<f64>().unwrap() != hz
            || c[3] != context
        {
            continue;
        }
        count += 1;
        let expected = c[7].parse::<f64>().ok();
        let (actual, actual_state, tol) = match c[4] {
            "balance_L_over_R" => (snap.balance_db, balance_state, 0.01),
            "corr" => (
                snap.correlation,
                if snap.correlation.is_some() {
                    "numeric"
                } else {
                    "unavailable"
                },
                0.01,
            ),
            "mono_sum_display" => {
                let m = mono[c[9].parse::<usize>().unwrap()].map(f64::from);
                (
                    m,
                    if m.is_some() {
                        "numeric"
                    } else {
                        "unavailable"
                    },
                    0.1,
                )
            }
            "mono_sum_raw" => (None, "not_product_output", 0.),
            _ => panic!("metric"),
        };
        let ok = actual_state == c[8]
            && (actual
                .zip(expected)
                .is_some_and(|(a, b)| (a - b).abs() <= tol)
                || actual.is_none() && expected.is_none());
        let status = if actual_state == "not_product_output" {
            "NOT_PRODUCT_OUTPUT"
        } else if ok {
            "PASS"
        } else {
            "FAIL"
        };
        bad += usize::from(status == "FAIL");
        writeln!(
            out,
            "{rate}\t{case}\t{hz}\t{context}\t{}\t{}\t{}\t{}\t{status}",
            c[4],
            c[5],
            c[7],
            actual.map(|v| v.to_string()).unwrap_or_default()
        )
        .unwrap();
    }
    assert_eq!(count, 4);
    assert_eq!(bad, 0);
}

#[test]
#[ignore = "actual AUTO stereo one_axis band boundary, native supervisor"]
fn n1835_stereo_out_of_range_44100() {
    use kirin_measure::measure_probe_response::{QuietFloor, SweepNoiseFloor};
    use kirin_measure::measure_purpose_plan::stereo::{StereoStimulusBasis, StereoSweepPlan};
    let floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap();
    for basis in [StereoStimulusBasis::LeftRight, StereoStimulusBasis::MidSide] {
        let plan = StereoSweepPlan::prepare(basis, 44100, -18., -18.).unwrap();
        for axis in plan.passes() {
            let pre = plan.render_pass_offline(axis).unwrap();
            let post = pre
                .iter()
                .flat_map(|p| p.iter().copied())
                .collect::<Vec<_>>();
            let grid = [16000., 20000.];
            // No tail was recorded after any take.
            let take = (&post[..], &[][..]);
            let values = plan
                .one_axis(axis, &pre, [take; 3], [0.; 3], floor, &grid)
                .unwrap();
            assert_eq!(values.len(), 2);
            assert!(values[0].1.iter().flatten().any(Option::is_some));
            assert!(values[1].1.iter().flatten().all(Option::is_none));
        }
    }
}

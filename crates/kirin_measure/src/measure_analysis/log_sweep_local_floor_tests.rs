//! ⑲: the linear response, the waterfall and the decay bands must use the
//! noise of their own window and frequency, not the one bound of the whole band.
use super::*;

/// Flat path of -40 dB. `ratio` sets the background so that the *common* bound
/// (the weakest excitation, at the top of the band) is that part of the gain.
/// The first test hides the response behind ten times it, the second hides the
/// waterfall behind it summed over a window.
fn weak_path(ratio: f64, hum: f64) -> (Vec<f32>, Separated, QualifiedSweepObservation) {
    let rate = 48_000;
    let gain = 0.01;
    let pre = sweep(rate);
    let unit = inverse_floor(&pre, rate, measured(1e-9)).unwrap() / 1e-9;
    let rms = ratio * gain / unit;
    let floor = measured(rms);
    let line = |i: usize| (hum * (2. * PI * 1000. * i as f64 / f64::from(rate)).sin()) as f32;
    let post: Vec<f32> = pre
        .iter()
        .enumerate()
        .map(|(i, x)| (gain as f32) * x + line(i))
        .collect();
    let quiet: Vec<f32> = (0..16_384).map(line).collect();
    let take = Take::from_aligned_capture(
        ticket(),
        NonZeroU64::new(1).unwrap(),
        &pre,
        &post,
        rate,
        0.0,
        floor,
    )
    .unwrap();
    let tolerance = inverse_floor(&pre, rate, floor).unwrap();
    let parts = Separated::from_measured(&take, rate, tolerance)
        .unwrap()
        .with_reference(
            &pre,
            floor,
            Outside {
                after: &[],
                quiet: &quiet,
            },
        )
        .unwrap();
    (pre, parts, take)
}

fn gain_at(take: &QualifiedSweepObservation, pre: &[f32], hz: f64) -> Option<f64> {
    let k = (hz * pre.len() as f64 / 48_000.).round() as usize;
    take.bins()[k].gain_db
}

fn line_at(rows: &[(f64, Option<f64>)], hz: f64) -> Option<f64> {
    rows.iter().find(|b| b.0 == hz).unwrap().1
}

#[test]
fn a_weak_response_is_read_where_its_own_floor_allows() {
    let (pre, parts, mut take) = weak_path(0.3, 0.);
    parts.linear_response(&mut take).unwrap();
    for hz in [100., 1000.] {
        let db = gain_at(&take, &pre, hz).unwrap_or_else(|| panic!("no gain at {hz} Hz"));
        assert!((db + 40.).abs() < 0.1, "{hz}: {db}");
    }
}

#[test]
fn a_weak_path_keeps_its_first_line_and_claims_no_tail_of_its_own() {
    let (_, parts, _) = weak_path(0.05, 0.);
    let rows = parts.waterfall().expect("lines");
    assert!(line_at(&rows[0].1, 1000.).is_some());
    // The band limit of the analysis rings at the low end; a flat path has no
    // reverberation, so no later line, no decaying band and no time to -60 dB.
    for row in &rows[1..] {
        assert!(row.1.iter().all(|b| b.1.is_none()), "{} ms", row.0);
    }
    let trace = parts.aligned_trace().unwrap();
    assert!(trace.bands.is_empty());
    assert_eq!(trace.decay_seconds, None);
}

#[test]
fn a_weak_recirculating_tail_is_still_drawn_and_timed() {
    // RT60 0.5 s through one 10 ms line, at the same quiet background.
    let (pre, rate, gain) = (sweep(48_000), 48_000_u32, 0.01_f64);
    let (delay, fall) = (480, 10_f64.powf(-3. * 480. / 48_000. / 0.5));
    let mut wet = vec![0.0_f64; pre.len()];
    let post: Vec<f32> = (0..pre.len())
        .map(|i| {
            if i >= delay {
                wet[i] = fall * (0.3 * f64::from(pre[i - delay]) + wet[i - delay]);
            }
            (gain * (f64::from(pre[i]) + wet[i])) as f32
        })
        .collect();
    let unit = inverse_floor(&pre, rate, measured(1e-9)).unwrap() / 1e-9;
    let floor = measured(0.0005 * gain / unit);
    let id = NonZeroU64::new(1).unwrap();
    let take = Take::from_aligned_capture(ticket(), id, &pre, &post, rate, 0.0, floor).unwrap();
    let tolerance = inverse_floor(&pre, rate, floor).unwrap();
    let outside = Outside {
        after: &[],
        quiet: &[0.; 16_384],
    };
    let parts = Separated::from_measured(&take, rate, tolerance)
        .and_then(|p| p.with_reference(&pre, floor, outside))
        .unwrap();
    let rows = parts.waterfall().expect("lines");
    let middle = &rows[rows.len() / 2];
    assert!(line_at(&middle.1, 1000.).is_some(), "{} ms", middle.0);
    let trace = parts.aligned_trace().unwrap();
    assert!(!trace.bands.is_empty());
    let time = trace.decay_seconds.expect("a time to -60 dB");
    assert!(time > 0.3 && time < 0.7, "{time}");
}

#[test]
fn hum_in_the_quiet_output_is_never_drawn_as_a_tail() {
    // A line half as large as the path's own gain, at 1 kHz.
    let (_, parts, _) = weak_path(0.05, 0.005);
    let rows = parts.waterfall().expect("lines");
    for row in &rows[rows.len() / 2..] {
        assert_eq!(line_at(&row.1, 1000.), None, "{} ms", row.0);
    }
}

/// Numbers audit 1, counter-example 19: a response of 0.01 (-40 dB) under a
/// common bound of 0.00005; the old first waterfall row dropped everything
/// below 1024 x that bound.
#[test]
fn numbers1_counter_19_weak_response_is_read_by_its_own_floor() {
    let (pre, parts, mut take) = weak_path(0.005, 0.);
    parts.linear_response(&mut take).unwrap();
    let rows = parts.waterfall().expect("lines");
    for hz in [100., 1000., 10_000.] {
        let db = gain_at(&take, &pre, hz);
        println!(
            "NUM1\t19\t48000\t{hz} Hz\tgain_dB {db:?}\twaterfall_first_row {:?}\ttruth -40",
            line_at(&rows[0].1, hz)
        );
        assert!((db.unwrap() + 40.).abs() < 0.1);
        assert!(line_at(&rows[0].1, hz).is_some());
    }
}

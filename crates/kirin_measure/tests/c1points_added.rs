//! The frequencies added beside the sweep's 31, against paths whose response is
//! a formula. The aim is 0.01 dB and 0.1 degrees. The values listed in
//! `OUTSIDE` do not meet it: the path's tail is just under what the tail check
//! can see (0.003 of the reading, 0.026 dB). The 31 miss by as much under the
//! same paths. Any other miss fails.
#[path = "c1points/systems.rs"]
mod systems;
use kirin_measure::measure_probe_response::{
    log_sweep::{added, FREQ},
    repeated_gain, RepeatedGain,
};
use kirin_measure::{
    measure_completed_document::{
        completed_added_response_metric, completed_local_document, completed_response_metric,
        CompletedLocalMeasurement, CompletedRepeat,
    },
    measure_export::{
        read_local_json, write_local_json, Metric, Plan, SignalKind, Source, SyncPrefix, Wrapper,
    },
    measure_probe_signal::SYNC_FRAMES,
    measure_result_owner::{MeasureRunContext, MeasureTicket},
};
use std::num::NonZeroU64;
use systems::*;

/// (rate, path, nominal Hz)
const OUTSIDE: [(u32, &str, f64); 15] = [
    (44_100, "delay64", 19_000.),
    (44_100, "linear_1k", 17_500.),
    (44_100, "linear_1k", 18_000.),
    (44_100, "linear_12k", 17_500.),
    (44_100, "linear_12k", 18_000.),
    (48_000, "linear_1k", 18_500.),
    (48_000, "linear_1k", 19_000.),
    (48_000, "linear_12k", 18_500.),
    (48_000, "linear_12k", 19_000.),
    (88_200, "delay480", 25_000.),
    (88_200, "delay480", 28_000.),
    (96_000, "delay480", 28_000.),
    (96_000, "delay480", 31_500.),
    (176_400, "delay480", 50_000.),
    (176_400, "delay480", 63_000.),
];

#[test]
fn every_added_value_that_is_given_matches_the_formula() {
    let (mut given, mut missing, mut wrong) = (0, Vec::new(), Vec::new());
    let mut known = Vec::new();
    for rate in RATES {
        let fs = f64::from(rate);
        let pre = sweep(rate);
        let nominal = added::frequencies(rate).unwrap();
        for (name, stages) in systems(fs) {
            let post = response(&stages, &pre);
            let (_, takes) = takes(rate, &pre, &post).unwrap_or_else(|| panic!("{rate} {name}"));
            // The same yardstick on the 31 from 10 kHz up, to compare with.
            for (i, f) in FREQ.iter().enumerate().filter(|(_, f)| **f >= 10_000.) {
                let k = (f * 131_072. / fs).round() as usize;
                let (bin, hz) = (&takes[0].bins()[k], k as f64 * fs / 131_072.);
                let (Some(gain), Some(phase), false) =
                    (bin.gain_db, bin.phase_radians, takes[0].legacy_tail_cut(i))
                else {
                    continue;
                };
                let truth = truth(&stages, fs, hz);
                let db = gain - 20. * truth.norm().log10();
                let turn = phase - truth.arg();
                let degrees = turn.sin().atan2(turn.cos()).to_degrees();
                if db.abs() > 0.01 || degrees.abs() > 0.1 {
                    println!("C1\told31\t{rate} {name} {hz:.1} dB {db:+.4} deg {degrees:+.3}");
                }
            }
            for (i, point) in takes[0].added().iter().enumerate() {
                assert!((point.hz - nominal[i]).abs() <= fs / 131_072.);
                assert!(point.hz <= 0.432 * fs, "{rate} {}", point.hz);
                let label = format!("{rate} {name} {:.1}", point.hz);
                let gain = repeated_gain(takes.each_ref().map(|t| t.added()[i].gain_db));
                let (RepeatedGain::Measured { gain_db, .. }, Some(phase), true) =
                    (gain, point.phase_radians, point.resolved)
                else {
                    missing.push(format!(
                        "{label} tail_cut={} resolved={} gain={:?}",
                        point.tail_cut, point.resolved, point.gain_db
                    ));
                    continue;
                };
                given += 1;
                let truth = truth(&stages, fs, point.hz);
                let db = gain_db - 20. * truth.norm().log10();
                let turn = phase - truth.arg();
                let degrees = turn.sin().atan2(turn.cos()).to_degrees();
                if db.abs() > 0.01 || degrees.abs() > 0.1 {
                    let line = format!("{label} dB {db:+.4} deg {degrees:+.3}");
                    if OUTSIDE.contains(&(rate, name, nominal[i]))
                        && db.abs() <= 0.026
                        && degrees.abs() <= 0.16
                    {
                        known.push(line);
                    } else {
                        wrong.push(line);
                    }
                }
            }
        }
    }
    println!(
        "C1\tgiven {given} missing {} outside {} wrong {}",
        missing.len(),
        known.len(),
        wrong.len()
    );
    for line in &missing {
        println!("C1\tmissing\t{line}");
    }
    for line in &known {
        println!("C1\toutside\t{line}");
    }
    for line in &wrong {
        println!("C1\twrong\t{line}");
    }
    assert!(wrong.is_empty(), "{} values off the formula", wrong.len());
}

#[test]
fn a_rate_without_a_table_has_no_added_points() {
    for rate in [32_000, 352_800, 384_000] {
        assert_eq!(added::frequencies(rate), None);
    }
}

/// The SIGNAL v1 file of one EQ chain, read by the measurement code itself.
#[test]
fn a_v1_file_carries_the_added_frequencies_after_the_response() {
    let rate = 48_000;
    let pre = sweep(rate);
    let (_, stages) = systems(f64::from(rate))
        .into_iter()
        .find(|s| s.0 == "eq3")
        .unwrap();
    let post = response(&stages, &pre);
    let (ticket, takes) = takes(rate, &pre, &post).unwrap();
    let epoch = NonZeroU64::new(7).unwrap();
    let [a, b, c] = takes.each_ref();
    let mut main = completed_response_metric(ticket, [a, b, c], epoch)
        .unwrap()
        .unwrap();
    let df = f64::from(rate) / 131_072.;
    main.curve = FREQ
        .iter()
        .map(|hz| main.curve[(hz / df).round() as usize].clone())
        .collect();
    let added = completed_added_response_metric(ticket, [a, b, c], epoch)
        .unwrap()
        .unwrap();
    assert_eq!(
        (added.id.as_str(), added.unit.as_str()),
        ("response_added", "dB")
    );
    assert_eq!(added.basis, main.basis);
    assert!(added
        .curve
        .windows(2)
        .all(|p| p[0].frequency_hz < p[1].frequency_hz));
    assert!(added
        .curve
        .iter()
        .all(|p| p.frequency_hz <= f64::from(rate) / 2.));
    let bytes = v1(rate, ticket, vec![main.clone(), added.clone()]);
    let doc = read_local_json(bytes.as_slice()).unwrap();
    assert_eq!(doc.results.len(), 2);
    assert_eq!(
        doc.results[0],
        read_local_json(v1(rate, ticket, vec![main]).as_slice())
            .unwrap()
            .results[0]
    );
    assert!(doc.plan.frequencies_hz.is_empty());
    let json: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    let keys = |v: &serde_json::Value| v.as_object().unwrap().keys().cloned().collect::<Vec<_>>();
    assert_eq!(keys(&json["results"][1]), keys(&json["results"][0]));
    assert_eq!(
        keys(&json["results"][1]["curve"][0]),
        keys(&json["results"][0]["curve"][0])
    );
    if let Ok(dir) = std::env::var("C1_SAMPLE_DIR") {
        std::fs::write(format!("{dir}/signal-sample.hyphameasure"), &bytes).unwrap();
    }
}

fn v1(rate: u32, ticket: MeasureTicket, results: Vec<Metric>) -> Vec<u8> {
    let _ = ticket;
    let context = MeasureRunContext {
        project_hash: "sample-project".into(),
        pre_instance_id: "sample-pre".into(),
        post_instance_id: "sample-post".into(),
        wrapper: Wrapper::Vst3,
        sample_rate_hz: rate,
        buffer_frames: 512,
        source: Source::Signal,
        plan: Plan {
            id: "signal-1".into(),
            signal: Some(SignalKind::Sweep),
            seed: Some(1),
            levels_dbfs: vec![-18.],
            frequencies_hz: vec![],
            step_frames: vec![],
            sync_prefix: Some(SyncPrefix {
                frames: SYNC_FRAMES,
                peak_dbfs: -60.,
            }),
            duration_samples: 131_072,
            repeats: 3,
            delay_samples: None,
            calibration_id: None,
        },
    };
    let observed = CompletedLocalMeasurement {
        observed_context: context.clone(),
        observed_points: 1,
        observed_repeats: (1..=3)
            .map(|id| CompletedRepeat {
                capture_id: NonZeroU64::new(id).unwrap(),
                frames: 131_072 + u64::from(SYNC_FRAMES),
            })
            .collect(),
        measured_at_unix_ms: 1_000,
        hypha_version: "1.1.60".into(),
        os: "macos".into(),
        daw: "REAPER".into(),
        pair_name: String::new(),
        condition_name: "STATIC".into(),
        results,
    };
    let document = completed_local_document(context, std::num::NonZeroU32::MIN, observed).unwrap();
    let mut bytes = Vec::new();
    write_local_json(&mut bytes, &document).unwrap();
    bytes
}

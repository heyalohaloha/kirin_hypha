//! A take too short for the reading windows says so: the reader and the reason
//! agree sample for sample at the edge.

use super::super::gain_windows::{fewest_frames, read_gain_windows, windows_fit};
use super::super::harmonics::Repeatability;
use super::super::level_frequency::{GridKey, GridPoint};
use super::{judge_gain, Unrested};
use std::f64::consts::TAU;

const SECONDS: [f64; 6] = [0.1, 0.5, 0.6, 0.7, 1.0, 6.0];
const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const TONES: [f64; 5] = [20.0, 50.0, 100.0, 1_000.0, 10_000.0];

fn reader_and_reason(frames: usize, rate: f64, hz: f64) -> (bool, bool) {
    let pre: Vec<f64> = (0..frames)
        .map(|i| 0.1 * (TAU * hz * i as f64 / rate).sin())
        .collect();
    let post: Vec<f64> = pre.iter().map(|v| v * 0.5).collect();
    let read = read_gain_windows(&pre, &post, None, rate, hz).is_some();
    let mut point = GridPoint {
        key: GridKey {
            bin: 1,
            input_mdbfs: -18_000,
        },
        hz,
        measured_pre_peak_dbfs: -20.0,
        gain: Repeatability::NotMeasured,
        thd: Repeatability::NotMeasured,
        thd_limit_db: None,
        unrested: None,
    };
    judge_gain(&mut point, [&pre; 3], [&post; 3], rate);
    let short = point.unrested == Some(Unrested::TooShort);
    if short {
        assert_eq!(point.gain, Repeatability::NotMeasured);
    }
    (read, short)
}

#[test]
fn the_reader_and_the_reason_agree_at_the_edge() {
    for rate in RATES {
        for hz in TONES {
            let fewest = fewest_frames(rate.into(), hz).unwrap();
            for frames in [fewest - 1, fewest, fewest + 1] {
                let fits = frames >= fewest;
                assert_eq!(windows_fit(frames, rate.into(), hz), Some(fits));
                assert_eq!(
                    reader_and_reason(frames, rate.into(), hz),
                    (fits, !fits),
                    "{rate} Hz rate, {hz} Hz, {frames} frames"
                );
            }
        }
    }
}

/// `SHORT_SIGNAL_TABLE=<path>` writes the table out.
#[test]
fn one_second_holds_the_windows_from_20_hz_at_every_rate() {
    let mut table =
        String::from("seconds\trate\thz\tframes\tfits\tfewest_frames\tfewest_seconds\n");
    for seconds in SECONDS {
        for rate in RATES {
            for hz in TONES {
                let frames = (seconds * f64::from(rate)).round() as usize;
                let fewest = fewest_frames(rate.into(), hz).unwrap();
                let fits = windows_fit(frames, rate.into(), hz).unwrap();
                table.push_str(&format!(
                    "{seconds}\t{rate}\t{hz}\t{frames}\t{}\t{fewest}\t{:.6}\n",
                    if fits { "yes" } else { "no" },
                    fewest as f64 / f64::from(rate)
                ));
            }
        }
    }
    if let Some(path) = std::env::var_os("SHORT_SIGNAL_TABLE") {
        std::fs::write(path, &table).unwrap();
    }
    // The sentence on screen names 1 second (ProductTemporalReasons.h).
    for rate in RATES {
        assert_eq!(windows_fit(rate as usize, rate.into(), 20.0), Some(true));
    }
}

#[test]
fn a_tone_that_cannot_be_read_at_all_is_not_called_short() {
    assert_eq!(fewest_frames(48_000.0, 24_000.0), None);
    assert_eq!(windows_fit(48_000, 48_000.0, 0.0), None);
}

use super::*;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const LEVELS: [f64; 3] = [-24.0, -12.0, 0.0];

/// A second of a tone at `level` dBFS.
fn tone(rate: f64, hz: f64, level: f64, seconds: f64) -> Vec<f64> {
    let amplitude = 10f64.powf(level / 20.0);
    (0..(rate * seconds).round() as usize)
        .map(|i| amplitude * (TAU * hz * i as f64 / rate).sin())
        .collect()
}

/// Peak filter: +6 dB at 1 kHz, two octaves wide.
fn equalise(x: &[f64], rate: f64) -> Vec<f64> {
    let w = TAU * 1000.0 / rate;
    let (s, c) = w.sin_cos();
    let a = 10f64.powf(6.0 / 40.0);
    let alpha = s * (std::f64::consts::LN_2 / 2.0 * 2.0 * w / s).sinh();
    let b = [1.0 + alpha * a, -2.0 * c, 1.0 - alpha * a];
    let d = [1.0 + alpha / a, -2.0 * c, 1.0 - alpha / a];
    let (mut x1, mut x2, mut y1, mut y2) = (0.0, 0.0, 0.0, 0.0);
    x.iter()
        .map(|&v| {
            let y = (b[0] * v + b[1] * x1 + b[2] * x2 - d[1] * y1 - d[2] * y2) / d[0];
            (x2, x1, y2, y1) = (x1, v, y1, y);
            y
        })
        .collect()
}

/// The filter, then a compressor: RMS detector 5 ms, 3 ms attack, 100 ms
/// release, threshold -24 dB, 4:1.
fn compressor(x: &[f64], rate: f64) -> Vec<f64> {
    let pole = |seconds: f64| (-1.0 / (seconds * rate)).exp();
    let (detect, attack, release) = (pole(0.005), pole(0.003), pole(0.100));
    let (mut square, mut reduction) = (0.0, 0.0);
    equalise(x, rate)
        .into_iter()
        .map(|v| {
            square = detect * square + (1.0 - detect) * v * v;
            let over = (10.0 * f64::max(square, 1e-30).log10() + 24.0).max(0.0);
            let wanted = 0.75 * over;
            let a = if wanted > reduction { attack } else { release };
            reduction = a * reduction + (1.0 - a) * wanted;
            v * 10f64.powf(-reduction / 20.0)
        })
        .collect()
}

/// Every point of the compressor: after silence it reads as one value, the gain
/// of the same tone once settled. Straight after a full-scale tone it either
/// does the same or gives no single number, with a range holding that gain.
#[test]
fn a_compressor_never_reads_a_wrong_single_gain_in_either_order() {
    let mut wrong = Vec::new();
    let mut open = 0;
    for rate in RATES {
        let fs = f64::from(rate);
        for third in [14, 34, 52] {
            let hz = 20.0 * 2f64.powf(f64::from(third) / 6.0);
            for level in LEVELS {
                let sent = tone(fs, hz, level, 1.0);
                let long = tone(fs, hz, level, 4.0);
                let settled = read_gain_windows(&long, &compressor(&long, fs), None, fs, hz)
                    .unwrap()
                    .gains_db[2];
                for before in [None, Some(0.0)] {
                    let mut played = before.map_or_else(Vec::new, |l| tone(fs, hz, l, 1.0));
                    let skip = played.len();
                    played.extend_from_slice(&sent);
                    let back = compressor(&played, fs);
                    let got = read_gain_windows(&sent, &back[skip..], None, fs, hz).unwrap();
                    let holds =
                        |low: f64, high: f64| (low - LINE_DB..=high + LINE_DB).contains(&settled);
                    let good = match got.settling {
                        Settling::Single(value) => (value - settled).abs() <= LINE_DB,
                        Settling::Settling { low, high }
                        | Settling::Moving { low, high }
                        | Settling::Noise { low, high } => {
                            open += 1;
                            before.is_some() && holds(low, high)
                        }
                    };
                    if !good {
                        wrong.push(format!(
                            "{rate} {third} {level} {before:?}: {:?} / {settled}",
                            got.settling
                        ));
                    }
                }
            }
        }
    }
    println!("COMP open={open} of 108 after a full-scale tone");
    assert!(wrong.is_empty(), "{}", wrong.join("\n"));
}

/// Gain that returns as exponentials (size in dB, time constant in seconds).
fn moving(stages: &[(f64, f64)]) -> Settling {
    let (fs, hz) = (48_000.0, 1000.0);
    let sent = tone(fs, hz, -12.0, 1.0);
    let back: Vec<f64> = sent
        .iter()
        .enumerate()
        .map(|(i, &v)| {
            let t = i as f64 / fs;
            let db: f64 = stages.iter().map(|&(a, tau)| a * (-t / tau).exp()).sum();
            v * 10f64.powf(db / 20.0)
        })
        .collect();
    read_gain_windows(&sent, &back, None, fs, hz)
        .unwrap()
        .settling
}

#[test]
fn a_level_still_returning_is_not_one_value() {
    for stages in [
        &[(0.11, 1.0)][..],
        &[(-0.11, 1.0)],
        &[(3.0, 0.05), (0.15, 4.0)],
        &[(2.85, 0.06), (0.15, 10.0)],
    ] {
        let got = moving(stages);
        assert!(
            matches!(got, Settling::Settling { .. }),
            "{stages:?} {got:?}"
        );
    }
    assert!(matches!(moving(&[]), Settling::Single(v) if v.abs() < 1e-9));
}

/// Whole numbers of 16 or 24 bit steps, or 32 bit float: what a DAW hands back.
fn as_played(x: &[f64], bits: u32) -> Vec<f64> {
    let full = 2f64.powi(bits as i32 - 1);
    x.iter()
        .map(|&v| match bits {
            32 => f64::from(v as f32),
            _ => (v * full).round() / full,
        })
        .collect()
}

/// An EQ has one gain at each frequency. Repeated takes are the same bits, so
/// the noise is zero, and the rounding of 32 bit samples (a step of 4e-7 dB at
/// 101 Hz) must not read as a level that never settles.
#[test]
fn an_eq_heard_in_32_or_24_bit_audio_is_one_value() {
    for rate in [44_100.0, 48_000.0, 96_000.0] {
        for bits in [32, 24] {
            for level in [-24.0, -12.0, 0.0] {
                for hz in [31.6, 101.0, 254.0, 1_016.0, 2_281.0, 6_451.0, 8_127.0] {
                    let frames = fewest_frames(rate, hz).unwrap().max(rate as usize);
                    let sent = as_played(&tone(rate, hz, level, frames as f64 / rate), 32);
                    let back = as_played(&equalise(&sent, rate), bits);
                    let got = read_gain_windows(&sent, &back, Some(&back), rate, hz).unwrap();
                    assert!(
                        matches!(got.settling, Settling::Single(v) if v == got.gains_db[2]),
                        "{rate} {bits} {level} {hz}: {got:?}"
                    );
                }
            }
        }
    }
}

/// A compressor at rest under a steady tone has one gain too. Its detector follows
/// the wave, so the windows ripple in the seventh to fourth decimal of a decibel.
/// These are QUICK's frequencies. A tone whose samples nearly repeat (2281 Hz at
/// 44.1 kHz) beats against the detector for a second, and stays a range.
#[test]
fn a_settled_compressor_heard_in_32_bit_audio_is_one_value() {
    // Peak detector, 4:1 at -18 dBFS: attack and release in seconds.
    let squeeze = |x: &[f64], rate: f64, attack: f64, release: f64| -> Vec<f64> {
        let pole = |seconds: f64| (-1.0 / (seconds * rate)).exp();
        let (up, down) = (pole(attack), pole(release));
        let mut envelope = 0.0f64;
        x.iter()
            .map(|&v| {
                let p = if v.abs() > envelope { up } else { down };
                envelope = p * envelope + (1.0 - p) * v.abs();
                let over = 20.0 * envelope.max(1e-12).log10() + 18.0;
                v * 10f64.powf(-0.75 * over.max(0.0) / 20.0)
            })
            .collect()
    };
    for rate in [44_100.0, 48_000.0, 96_000.0] {
        for (attack, release) in [(0.001, 0.05), (0.003, 0.05), (0.001, 0.1), (0.01, 0.1)] {
            for level in [-24.0, -12.0, 0.0] {
                for hz in [101.0, 1_016.0, 8_127.0] {
                    let sent = as_played(&tone(rate, hz, level, 1.0), 32);
                    let back = as_played(&squeeze(&sent, rate, attack, release), 32);
                    let got = read_gain_windows(&sent, &back, Some(&back), rate, hz).unwrap();
                    assert!(
                        matches!(got.settling, Settling::Single(_)),
                        "{rate} {attack} {release} {level} {hz}: {got:?}"
                    );
                }
            }
        }
    }
}

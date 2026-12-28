//! N1835: state checks through the product's actual measurement entry point.
//! Independent input definitions and state truth are fixed before product execution.
use kirin_measure::measure_offline::imd_temporal::{analyze_three_with_range, ImdTemporal};
use kirin_measure::measure_offline::intermodulation::ImdRecipe;
use std::{
    collections::BTreeMap,
    env,
    f64::consts::{PI, TAU},
    fs,
    io::Write,
    path::PathBuf,
};

fn fixture(rate: u32, recipe: &str, phase: u32, take: u32) -> Vec<f64> {
    let fs = f64::from(rate);
    let lp = f64::from(phase) * PI / 4.;
    let hp = 0.13 * f64::from(phase);
    let mut out: Vec<f64> = (0..rate)
        .map(|i| {
            let t = f64::from(i) / fs;
            let mut l = TAU * 60. * t + lp;
            let mut c = TAU * 7000. * t + hp;
            match recipe {
                "clip_then_lowcut" => (0.25 * l.sin() + 0.0625 * c.sin()).clamp(-0.18, 0.18),
                "hum50_-70" | "hum60_-70" => {
                    let hz = if recipe.starts_with("hum50") {
                        50.
                    } else {
                        60.
                    };
                    0.25 * l.sin()
                        + 0.0625 * (1. + 0.03 * l.sin()) * c.sin()
                        + 2_f64.sqrt() * 10_f64.powf(-70. / 20.) * (TAU * hz * t + 0.4 * lp).sin()
                }
                "release100ms" => {
                    let d = 0.03 * (1. + 1.2 * (-t / 0.1).exp());
                    0.25 * l.sin() + 0.0625 * (1. + d * l.sin()) * c.sin()
                }
                "tape_PM0.5" | "tape_PM6" => {
                    let hz = if recipe == "tape_PM0.5" { 0.5 } else { 6. };
                    let j = 0.0001 * (TAU * hz * t + lp).sin();
                    l += TAU * 60. * j;
                    c += TAU * 7000. * j;
                    0.25 * l.sin() + 0.0625 * (1. + 0.03 * l.sin()) * c.sin()
                }
                "between_take_drift" => {
                    let d = 0.03 * 10_f64.powf(f64::from(take - 1) / 20.);
                    0.25 * l.sin() + 0.0625 * (1. + d * l.sin()) * c.sin()
                }
                _ => panic!("unknown recipe {recipe}"),
            }
        })
        .collect();
    if recipe == "clip_then_lowcut" {
        let k = (PI * 30. / fs).tan();
        let b = 1. / (1. + k);
        let a = (1. - k) / (1. + k);
        let mut prev = *out.last().unwrap();
        let mut v = 0.;
        for &x in &out {
            v = b * (x - prev) + a * v;
            prev = x;
        }
        v /= 1. - a.powf(fs);
        prev = *out.last().unwrap();
        for x in &mut out {
            let n = *x;
            v = b * (n - prev) + a * v;
            prev = n;
            *x = v;
        }
    }
    out.iter_mut().for_each(|x| *x = f64::from(*x as f32));
    out
}
#[test]
#[ignore = "explicit N1835 fixture prefix and one rate/recipe/phase partition required"]
fn n1835_native_harness() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let phase: u32 = env::var("KIRIN_N1835_PHASE").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let output = PathBuf::from(env::var_os("KIRIN_N1835_OUTPUT").unwrap());
    let mut groups = BTreeMap::new();
    for row in include_str!("n1835/correlated.tsv").lines().skip(1) {
        let c: Vec<&str> = row.split('\t').collect();
        assert_eq!(c.len(), 10);
        if c[0].parse::<u32>().unwrap() == rate
            && c[1] == recipe
            && c[8].parse::<u32>().unwrap() == phase
        {
            assert!(groups
                .insert(c[9].parse::<u32>().unwrap(), (row, c[7]))
                .is_none());
        }
    }
    assert_eq!(groups.len(), 3);
    let pcm = [1, 2, 3].map(|take| fixture(rate, &recipe, phase, take));
    let mut input_diff: f64 = 0.;
    for (i, samples) in pcm.iter().enumerate() {
        let raw = fs::read(dir.join(format!("{rate}-{recipe}-{phase}-{}.f32", i + 1))).unwrap();
        assert_eq!(raw.len(), 4096 * 4);
        for (sample, bytes) in samples.iter().zip(raw.as_chunks::<4>().0.iter()) {
            let other = f64::from(f32::from_le_bytes(*bytes));
            assert!(other.is_finite() && sample.is_finite());
            input_diff = input_diff.max((sample - other).abs());
        }
    }
    assert!(
        input_diff <= 1e-6,
        "Python/Rust fixture mismatch {input_diff}"
    );
    let (actual, range) = analyze_three_with_range(
        pcm.each_ref().map(|p| p.as_slice()),
        f64::from(rate),
        ImdRecipe::Smpte,
        0.5,
    );
    let mut file = fs::File::create(output).unwrap();
    writeln!(file,"rate\trecipe\tlevel\tnoise\tmetric\ttruth\ttolerance\tstate\tphase\ttake\tactual_state\tactual_low\tactual_high\tactual_bits_low\tactual_bits_high\tinput_max_diff\tpass").unwrap();
    let mut failed = 0;
    for (row, state) in groups.values() {
        let pass = match *state {
            "static_no_false_moved" => {
                matches!(
                    actual,
                    ImdTemporal::SingleAllowed | ImdTemporal::Unsettled | ImdTemporal::Insufficient
                ) || format!("{actual:?}") == "NoiseRange"
            }
            "settled_single" => actual == ImdTemporal::SingleAllowed,
            "moved" => actual == ImdTemporal::Moved,
            "between_take_varying" => actual == ImdTemporal::Varying,
            _ => panic!("unknown expected state {state}"),
        };
        failed += usize::from(!pass);
        let (lo, hi, lb, hb) = match range {
            Some([l, h]) if l.is_finite() && h.is_finite() => (
                format!("{l:.17e}"),
                format!("{h:.17e}"),
                format!("{:016x}", l.to_bits()),
                format!("{:016x}", h.to_bits()),
            ),
            _ => (String::new(), String::new(), String::new(), String::new()),
        };
        writeln!(
            file,
            "{row}\t{actual:?}\t{lo}\t{hi}\t{lb}\t{hb}\t{input_diff:.17e}\t{}",
            if pass { "PASS" } else { "FAIL" }
        )
        .unwrap();
    }
    file.flush().unwrap();
    assert_eq!(failed, 0, "N1835 state mismatches (actual TSV retained)");
}

#[path = "n1835/level.rs"]
mod level;

#[path = "n1835/time.rs"]
mod time;

#[path = "n1835/stereo.rs"]
mod stereo;

#[path = "n1835/distortion.rs"]
mod distortion;

#[path = "n1835/sweep.rs"]
mod sweep;

#[path = "n1835/holdout.rs"]
mod holdout;

#[path = "n1835/noise.rs"]
mod noise;

#[path = "n1835/fold.rs"]
mod fold;

#[path = "n1835/level_independent.rs"]
mod level_independent;

#[path = "n1835/stereo_energy.rs"]
mod stereo_energy;

#[path = "n1835/level_sharpness.rs"]
mod level_sharpness;

#[path = "n1835/level_vendor.rs"]
mod level_vendor;

#[path = "n1835/low_control.rs"]
mod low_control;

#[path = "n1835/time_supplement.rs"]
mod time_supplement;

#[path = "n1835/quiet_full.rs"]
mod quiet_full;

#[path = "n1835/harmonics_os.rs"]
mod harmonics_os;

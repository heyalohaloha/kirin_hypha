//! The real take bodies through synthetic chains. Expected numbers are computed
//! here from the chain itself, not with the analysis under test.
use super::*;
use crate::measure_auto_inventory::session::Cell;
use crate::measure_probe_signal::program::resolve_cell;
use std::f64::consts::TAU;

const RATE: u32 = 48_000;
const FS: f64 = RATE as f64;

fn body(family: Family) -> Vec<f32> {
    let cell = resolve_cell(Cell::Single(family), RATE, NonZeroU64::MIN, 1, 0.0).unwrap();
    cell.program.table().samples().to_vec()
}

/// Direct form biquad; `high` selects the response.
fn biquad(x: &[f64], hz: f64, q: f64, high: bool) -> Vec<f64> {
    let w = TAU * hz / FS;
    let (s, c) = w.sin_cos();
    let alpha = s / (2. * q);
    let (b0, b1) = if high {
        ((1. + c) / 2., -(1. + c))
    } else {
        ((1. - c) / 2., 1. - c)
    };
    let a0 = 1. + alpha;
    let (a1, a2) = (-2. * c, 1. - alpha);
    let (mut x1, mut x2, mut y1, mut y2) = (0., 0., 0., 0.);
    x.iter()
        .map(|&v| {
            let y = (b0 * v + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2) / a0;
            (x2, x1, y2, y1) = (x1, v, y1, y);
            y
        })
        .collect()
}

fn through(x: &[f64]) -> Vec<f64> {
    x.to_vec()
}
fn high_pass_80(x: &[f64]) -> Vec<f64> {
    biquad(x, 80., std::f64::consts::FRAC_1_SQRT_2, true)
}
fn saturate(x: &[f64]) -> Vec<f64> {
    x.iter().map(|v| (2. * v).tanh() / 2.).collect()
}

/// Peak detector compressor, 4:1 above -24 dBFS, attack 10 ms, release 200 ms.
/// Returns the gain of every sample.
fn compressor_gain(x: &[f64]) -> Vec<f64> {
    let attack = (-1. / (0.010 * FS)).exp();
    let release = (-1. / (0.200 * FS)).exp();
    let mut level = 0.0_f64;
    x.iter()
        .map(|v| {
            let a = v.abs();
            let k = if a > level { attack } else { release };
            level = a + k * (level - a);
            let over = 20. * level.max(1e-9).log10() + 24.;
            10_f64.powf(-over.max(0.) * 0.75 / 20.)
        })
        .collect()
}
/// Two bands (fourth order, 500 Hz); only the low one is compressed.
fn split(x: &[f64]) -> (Vec<f64>, Vec<f64>) {
    let q = std::f64::consts::FRAC_1_SQRT_2;
    let low = biquad(&biquad(x, 500., q, false), 500., q, false);
    let high = biquad(&biquad(x, 500., q, true), 500., q, true);
    (low, high)
}
fn low_compressor(x: &[f64]) -> Vec<f64> {
    let (low, high) = split(x);
    let gain = compressor_gain(&low);
    low.iter()
        .zip(&high)
        .zip(&gain)
        .map(|((l, h), g)| l * g + h)
        .collect()
}
/// The whole signal is scaled by its own content below 200 Hz.
fn low_drives_high(x: &[f64]) -> Vec<f64> {
    let k = (-TAU * 200. / FS).exp();
    let mut low = 0.;
    x.iter()
        .map(|&v| {
            low = (1. - k) * v + k * low;
            v * (1. + 0.8 * low)
        })
        .collect()
}

fn run(family: Family, chain: fn(&[f64]) -> Vec<f64>) -> Vec<Metric> {
    let pre = body(family);
    let wide: Vec<f64> = pre.iter().map(|&v| f64::from(v)).collect();
    let post: Vec<f32> = chain(&wide).into_iter().map(|v| v as f32).collect();
    let take = (&pre[..], &post[..]);
    rows(family, &[take; 3], RATE)
}

/// Fourier sine coefficient of the saturator for one period of the given peak.
fn saturator_order(peak: f64, order: u32) -> f64 {
    (0..4096)
        .map(|i| {
            let t = f64::from(i) * TAU / 4096.;
            (2. * peak * t.sin()).tanh() / 2. * (f64::from(order) * t).sin()
        })
        .sum::<f64>()
        .abs()
        * 2.
        / 4096.
}

fn print(chain: &str, rows: &[Metric]) {
    for m in rows {
        println!(
            "{chain:<14} {:<24} {:?} value={:?} range={:?} spread={:?} {}",
            m.name, m.state, m.value, m.range, m.spread, m.basis
        );
    }
}

fn all(chain: fn(&[f64]) -> Vec<f64>, name: &str) -> Vec<Metric> {
    let out: Vec<_> = [Family::LowHarmonics, Family::LowModulation, Family::LowStep]
        .into_iter()
        .flat_map(|f| run(f, chain))
        .collect();
    print(name, &out);
    assert_eq!(
        out.iter().map(|m| (m.name, m.unit)).collect::<Vec<_>>(),
        [
            ("low_harmonics", "dBc"),
            ("high_band_modulation", "dB"),
            ("low_attack_and_release", "ms"),
            ("low_release", "ms"),
        ]
    );
    for m in &out {
        assert_eq!(m.state == Measured, m.value.is_some(), "{name} {}", m.name);
    }
    out
}

#[test]
fn through_and_high_pass_say_no_swing_and_no_change() {
    for (chain, name) in [
        (through as fn(&[f64]) -> Vec<f64>, "through"),
        (high_pass_80, "hpf80"),
    ] {
        let out = all(chain, name);
        assert_eq!(out[0].state, BelowFloor, "{name}");
        assert!(out[1].value.unwrap().abs() < 0.02, "{name}");
        assert_eq!(out[2].state, BelowFloor, "{name}");
        assert_eq!(out[3].state, BelowFloor, "{name}");
    }
}

#[test]
fn a_saturator_gives_its_third_order_and_its_swing() {
    let out = all(saturate, "tanh");
    let peak = 10_f64.powf(low::HARMONIC_PEAK_DBFS / 20.);
    let expected = 20. * (saturator_order(peak, 3) / saturator_order(peak, 1)).log10();
    let found = out[0].value.unwrap();
    println!("tanh harmonics expected {expected:.3} found {found:.3}");
    assert!((found - expected).abs() < 0.1);
    // Small signal gain of the saturator is sech^2 of twice the low level.
    let low_peak = 10_f64.powf(low::LOW_PEAK_DBFS / 20.);
    let swing = -20. * (1. / (2. * low_peak).cosh().powi(2)).log10();
    let found = out[1].value.unwrap();
    println!("tanh swing expected {swing:.3} found {found:.3}");
    assert!((found - swing).abs() < 0.2);
    // Memoryless: no time is claimed, only that it is inside one carrier period.
    for row in &out[2..] {
        assert_eq!((row.state, row.value), (BelowFloor, None), "{}", row.basis);
        if let Some([lower, upper]) = row.range {
            assert!(lower == 0. && upper <= 1000. / 60. + 1e-6);
        }
    }
}

/// 10 to 90 percent of the compressor's own gain between two settled levels.
fn true_time(gain: &[f64], from: usize, to: usize, a: f64, b: f64) -> f64 {
    let at = |part: f64| {
        (from..to)
            .find(|&i| (gain[i] - a) / (b - a) >= part)
            .unwrap()
    };
    (at(0.9) - at(0.1)) as f64 * 1000. / FS
}

#[test]
fn a_low_band_compressor_gives_its_attack_and_release() {
    let out = all(low_compressor, "comp2band");
    assert_eq!(out[0].state, Measured);
    assert!((-70.0..-10.0).contains(&out[0].value.unwrap()));
    assert!(out[1].value.unwrap() < 0.1);
    let wide: Vec<f64> = body(Family::LowStep)
        .iter()
        .map(|&v| f64::from(v))
        .collect();
    let gain = compressor_gain(&split(&wide).0);
    // One carrier period's mean, so the detector's ripple does not count.
    let period = (RATE / low::LOW_HZ) as usize;
    let smooth: Vec<f64> = (0..gain.len())
        .map(|i| {
            let span = &gain[i.saturating_sub(period / 2)..(i + period / 2).min(gain.len())];
            span.iter().sum::<f64>() / span.len() as f64
        })
        .collect();
    let parts = low::step_parts(RATE);
    let level = |end: usize| smooth[end - period];
    let (a, b, c) = (
        level(parts[0].end),
        level(parts[1].end),
        level(parts[2].end),
    );
    for (row, part, from, to, name) in [
        (&out[2], &parts[1], a, b, "attack"),
        (&out[3], &parts[2], b, c, "release"),
    ] {
        let truth = true_time(&smooth, part.start - period, part.end - period, from, to);
        let [lower, upper] = row.range.unwrap();
        println!("comp {name}: gain itself {truth:.1} ms, row {lower:.1}..{upper:.1} ms");
        assert_eq!(row.state, Measured);
        assert_eq!(row.value, Some(upper));
        // Each reading is a whole-period mean: allow one period either side.
        let slack = 1000. / 60.;
        assert!(truth >= lower - slack && truth <= upper + slack, "{name}");
    }
    assert!(out[3].value.unwrap() > 3. * out[2].value.unwrap());
}

#[test]
fn a_high_band_driven_by_the_low_tone_reports_its_swing() {
    let out = all(low_drives_high, "am");
    let k = (-TAU * 200. / FS).exp();
    let w = TAU * f64::from(low::LOW_HZ) / FS;
    let lp = (1. - k) / ((1. - k * w.cos()).powi(2) + (k * w.sin()).powi(2)).sqrt();
    let m = 0.8 * lp * 10_f64.powf(low::LOW_PEAK_DBFS / 20.);
    let expected = 20. * ((1. + m) / (1. - m)).log10();
    let found = out[1].value.unwrap();
    println!("am swing expected {expected:.3} found {found:.3}");
    assert!((found - expected).abs() < 0.2);
    assert_eq!(out[0].state, Measured);
    assert_eq!(out[2].state, BelowFloor);
    assert_eq!(out[3].state, BelowFloor);
}

/// The low band compressor with a release far longer than the take.
fn slow_release(x: &[f64]) -> Vec<f64> {
    let attack = (-1. / (0.010 * FS)).exp();
    let release = (-1. / (1.5 * FS)).exp();
    let mut level = 0.0_f64;
    x.iter()
        .map(|&v| {
            let a = v.abs();
            let k = if a > level { attack } else { release };
            level = a + k * (level - a);
            let over = 20. * level.max(1e-9).log10() + 24.;
            v * 10_f64.powf(-over.max(0.) * 0.75 / 20.)
        })
        .collect()
}

#[test]
fn a_release_longer_than_the_take_leaves_the_attack() {
    let rows = run(Family::LowStep, slow_release);
    print("slow release", &rows);
    assert_eq!(rows[0].state, Measured);
    assert_eq!((rows[1].state, rows[1].value), (NotMeasured, None));
    assert_eq!(rows[1].basis, "gain_not_settled_before_the_level_changes");
}

#[test]
fn takes_that_disagree_or_return_nothing_keep_no_number() {
    let pre = body(Family::LowModulation);
    let parts = low::modulation_parts(RATE);
    let mut swung = pre.clone();
    for (n, v) in swung[parts[2].all.clone()].iter_mut().enumerate() {
        *v *= 1. + 0.1 * (TAU * 60. * n as f64 / FS).sin() as f32;
    }
    let takes = [
        (&pre[..], &pre[..]),
        (&pre[..], &pre[..]),
        (&pre[..], &swung[..]),
    ];
    let row = &rows(Family::LowModulation, &takes, RATE)[0];
    assert_eq!((row.state, row.value), (Varying, None));
    let silent = vec![0.; pre.len()];
    let row = &rows(Family::LowModulation, &[(&pre[..], &silent[..]); 3], RATE)[0];
    assert_eq!(row.basis, "no_high_tone_returned_at_5000_hz");
    for family in [Family::LowHarmonics, Family::LowStep] {
        let pre = body(family);
        let silent = vec![0.; pre.len()];
        for row in rows(family, &[(&pre[..], &silent[..]); 3], RATE) {
            assert_eq!((row.state, row.value), (NotMeasured, None), "{}", row.basis);
        }
        let short = &pre[..pre.len() - 1];
        for row in rows(family, &[(short, short); 3], RATE) {
            assert_eq!(row.state, NotMeasured);
        }
    }
}

#[test]
fn each_low_body_fits_the_capture_bound_at_every_usual_rate() {
    for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for family in [Family::LowHarmonics, Family::LowModulation, Family::LowStep] {
            let cell = resolve_cell(Cell::Single(family), rate, NonZeroU64::MIN, 1, 0.0).unwrap();
            let frames = cell.recipe.frames.get();
            println!(
                "{family:?} {rate}: {:.3} s",
                frames as f64 / f64::from(rate)
            );
            assert!(frames <= 6 * u64::from(rate));
            // The level asked of the safety steps is never above the ceiling.
            assert!(cell.recipe.level_cdbfs <= -1100);
            assert!(
                cell.program
                    .table()
                    .samples()
                    .iter()
                    .all(|v| v.abs()
                        <= 10_f32.powf(f32::from(cell.recipe.level_cdbfs) / 2000.) + 1e-3)
            );
        }
    }
    for family in [Family::LowHarmonics, Family::LowModulation, Family::LowStep] {
        assert!(resolve_cell(Cell::Single(family), 48_000, NonZeroU64::MIN, 1, -30.).is_err());
    }
}

/// A swing the 5000 Hz tone already had on its own is not the low tone's doing.
#[test]
fn a_swing_without_the_low_tone_is_not_reported_as_its_swing() {
    fn at_the_low_frequency(x: &[f64]) -> Vec<f64> {
        wobble(x, f64::from(low::LOW_HZ))
    }
    fn slow(x: &[f64]) -> Vec<f64> {
        wobble(x, 7.0)
    }
    /// Gain moving by 1 % up and down at `hz`, whatever is being played.
    fn wobble(x: &[f64], hz: f64) -> Vec<f64> {
        x.iter()
            .enumerate()
            .map(|(n, v)| v * (1.0 + 0.01 * (TAU * hz * n as f64 / FS).sin()))
            .collect()
    }
    for chain in [at_the_low_frequency as fn(&[f64]) -> Vec<f64>, slow] {
        let found = run(Family::LowModulation, chain)[0].value.unwrap();
        // The raw swing of the mixed take alone reads 0.174 dB.
        assert!(found < 0.02, "{found}");
    }
}

/// A level detector ripples at twice the low tone: that is its doing too.
#[test]
fn a_swing_at_twice_the_low_tone_is_still_reported() {
    fn squared(x: &[f64]) -> Vec<f64> {
        let k = (-TAU * 200. / FS).exp();
        let mut low = 0.;
        x.iter()
            .map(|&v| {
                low = (1. - k) * v + k * low;
                v * (1. + 2.0 * low * low)
            })
            .collect()
    }
    let k = (-TAU * 200. / FS).exp();
    let w = TAU * f64::from(low::LOW_HZ) / FS;
    let lp = (1. - k) / ((1. - k * w.cos()).powi(2) + (k * w.sin()).powi(2)).sqrt();
    let a = lp * 10_f64.powf(low::LOW_PEAK_DBFS / 20.);
    // gain = 1 + a^2 - a^2 cos(2wt)
    let m = a * a / (1. + a * a);
    let expected = 20. * ((1. + m) / (1. - m)).log10();
    let found = run(Family::LowModulation, squared)[0].value.unwrap();
    println!("120 Hz swing expected {expected:.3} found {found:.3}");
    assert!((found - expected).abs() < 0.06 * expected + 0.02);
}

#[test]
fn a_bound_of_more_than_one_period_is_not_called_faster_than_one() {
    let period = 1000. / f64::from(low::LOW_HZ);
    let id = ("low_release", "ms");
    let wide = Edge::Bounds(0., 2. * period);
    let row = edge_row(id, "basis", [&wide; 3], period);
    assert_eq!(
        (row.state, row.range),
        (BelowFloor, Some([0., 2. * period]))
    );
    assert_eq!(
        row.basis,
        "gain_change_not_resolved_only_its_upper_bound_stands"
    );
    let narrow = Edge::Bounds(0., period);
    let row = edge_row(id, "basis", [&narrow; 3], period);
    assert_eq!(
        row.basis,
        "gain_change_faster_than_one_carrier_period_resolution"
    );
}

/// Truth at every usual rate: a swing that only comes with the low tone is read,
/// one that is always there is not, and plain paths read nothing.
#[test]
fn the_added_swing_holds_at_every_usual_rate_and_plain_path() {
    let depth = 0.02_f64;
    let truth = 20. * ((1. + depth) / (1. - depth)).log10();
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let cell = resolve_cell(
            Cell::Single(Family::LowModulation),
            rate,
            NonZeroU64::MIN,
            1,
            0.0,
        );
        let pre = cell.unwrap().program.table().samples().to_vec();
        let both = low::modulation_parts(rate)[2].all.clone();
        let wave = |n: usize, hz: f64| (TAU * hz * n as f64 / f64::from(rate)).sin() as f32;
        let read = |post: Vec<f32>| {
            let take = (&pre[..], &post[..]);
            let row = &rows(Family::LowModulation, &[take; 3], rate)[0];
            row.value.unwrap_or_else(|| panic!("{rate}: {}", row.basis))
        };
        let each = |f: &dyn Fn(usize, f32) -> f32| {
            read(pre.iter().enumerate().map(|(n, &v)| f(n, v)).collect())
        };
        let late = |n: usize| if n < 37 { 0. } else { pre[n - 37] };
        let mut seed = 1_u32;
        let dither: Vec<f32> = pre
            .iter()
            .map(|&v| {
                seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                v + (seed as f32 / u32::MAX as f32 - 0.5) / 32_768.
            })
            .collect();
        for (name, found) in [
            ("none", each(&|_, v| v)),
            ("gain", each(&|_, v| 0.5 * v)),
            ("delay", each(&|n, _| late(n))),
            ("dry_wet", each(&|n, v| 0.7 * v + 0.3 * late(n))),
            ("dither", read(dither.clone())),
            ("hum", each(&|n, v| v + 0.001 * wave(n, 50.))),
            ("always", each(&|n, v| v * (1. + 0.01 * wave(n, 60.)))),
        ] {
            println!("{rate} {name} truth 0 found {found:.4}");
            assert!(found < 0.02, "{rate} {name} {found}");
        }
        let only = each(&|n, v| {
            if both.contains(&n) {
                v * (1. + 0.02 * wave(n, 60.))
            } else {
                v
            }
        });
        println!("{rate} only_with_low truth {truth:.4} found {only:.4}");
        assert!((only - truth).abs() < 0.04 * truth, "{rate} {only}");
    }
}

#[path = "low_takes_floor_tests.rs"]
mod floor_tests;

use kirin_measure::measure_offline::{
    aliasing::analyze_folds_above_pre,
    harmonics::{analyze_captured_tone, Harmonics, Level},
    intermodulation::{analyze_imd_above_pre, ImdRecipe},
};
use std::{
    collections::BTreeMap,
    env,
    f64::consts::TAU,
    fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
pub(super) fn nonlin(name: &str, x: f64) -> f64 {
    match name {
        "identity" => x,
        "gain6" => x * 10_f64.powf(-6. / 20.),
        "polarity" => -x,
        "tanh" => (3. * x).tanh() / 3.,
        "asym" => ((4. * (x + 0.12)).tanh() - 0.48_f64.tanh()) / 4.,
        "clip" => x.clamp(-0.15, 0.15),
        "half" => x.max(0.),
        "quant16" | "quant12" | "quant3" => {
            let bits = name[5..].parse::<i32>().unwrap();
            let k = 2_f64.powi(bits - 1);
            (k * x).round_ties_even() / k
        }
        "H2" => x + 0.2 * x * x,
        "H3" => x + 0.6 * x * x * x,
        _ => panic!("unknown distortion recipe {name}"),
    }
}
fn samples(n: usize, bins: &[usize], weights: &[f64], gain: f64, name: &str) -> [Vec<f64>; 2] {
    (0..n)
        .map(|i| {
            let x = gain
                * bins
                    .iter()
                    .zip(weights)
                    .map(|(&k, &w)| w * (TAU * k as f64 * i as f64 / n as f64).sin())
                    .sum::<f64>();
            [f64::from(x as f32), f64::from(nonlin(name, x) as f32)]
        })
        .fold(
            [Vec::with_capacity(n), Vec::with_capacity(n)],
            |mut out, [a, b]| {
                out[0].push(a);
                out[1].push(b);
                out
            },
        )
}
fn as_number(x: Level) -> Option<f64> {
    if let Level::ObservedDb(v) = x {
        Some(v)
    } else {
        None
    }
}
fn harmonic(h: &Harmonics, order: &str) -> Option<Level> {
    let order = order.parse::<usize>().ok()?;
    h.harmonics
        .iter()
        .find(|q| q.order == order)
        .map(|q| q.post_dbc)
}
#[test]
#[ignore = "explicit N1830 oracle; one rate/level/recipe partition"]
fn distortion_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let level: i32 = env::var("KIRIN_N1835_LEVEL").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let path = env::var_os("KIRIN_N1835_DISTORTION_TSV").unwrap();
    let fs = f64::from(rate);
    let gain = 10_f64.powf(f64::from(level) / 20.);
    let n = 65536usize;
    let k = (1000. * n as f64 / fs).round() as usize;
    let alias = (0.2 * n as f64).round() as usize;
    let f = |name: &str, len: usize, bins: &[usize], weights: &[f64]| {
        let pcm = samples(len, bins, weights, gain, &recipe);
        let raw = fs::read(dir.join(format!("{name}.f32"))).unwrap();
        assert_eq!(raw.len(), 4096 * 2 * 4);
        for (i, b) in raw.as_chunks::<4>().0.iter().enumerate() {
            let v = f64::from(f32::from_le_bytes(*b));
            assert!(
                (pcm[i % 2][i / 2] - v).abs() <= 1e-6,
                "fixture {name} index {i}"
            );
        }
        pcm
    };
    let tone = f("tone", n, &[k], &[1.]);
    let tone = analyze_captured_tone(&tone[0], &tone[1], None, fs, k).ok();
    let ap = f("alias", n, &[alias], &[1.]);
    let folds = analyze_folds_above_pre(&ap[0], &ap[1], fs, alias, 10).ok();
    let sm = f("smpte", rate as usize, &[60, 7000], &[0.8, 0.2]);
    let sm = analyze_imd_above_pre(&sm[0], &sm[1], fs, [60, 7000], ImdRecipe::Smpte).ok();
    let tw = f("twin", rate as usize, &[19000, 20000], &[0.5, 0.5]);
    let tw = analyze_imd_above_pre(&tw[0], &tw[1], fs, [19000, 20000], ImdRecipe::Difference).ok();
    let mut lows = BTreeMap::new();
    for hz in [41, 61, 101, 157] {
        let p = f(&format!("low{hz}"), rate as usize, &[hz], &[1.]);
        lows.insert(hz, analyze_captured_tone(&p[0], &p[1], None, fs, hz).ok());
    }
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tlevel\trecipe\toversample\tfamily\tfreq\tharmonic_or_metric\tunit\tdense_unaliased\tsampled_folded\tproduct_expected_semantics\tstate\tactual\tbits\tproduct_state\tdifference\tstatus").unwrap();
    let mut rows = 0;
    let mut failed = 0;
    let mut unresolved = 0;
    for line in BufReader::new(fs::File::open(path).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 13);
        if c[0].parse::<u32>().unwrap() != rate
            || c[1].parse::<i32>().unwrap() != level
            || c[2] != recipe
        {
            continue;
        }
        rows += 1;
        let metric = c[6];
        let family = c[4];
        let v = match family {
            "Harmonics6" | "Harmonics18" => tone.as_ref().and_then(|h| harmonic(h, metric)),
            "THD+N" => tone.as_ref().map(|h| h.thdn_db),
            "LowHarmonics" => lows
                .get(&c[5].parse::<usize>().unwrap())
                .and_then(|h| h.as_ref())
                .and_then(|h| harmonic(h, metric)),
            "SMPTE" => sm.as_ref().map(|x| x.total_db),
            "TwinTone" => tw.as_ref().and_then(|t| {
                if metric == "sum" {
                    Some(t.total_db)
                } else {
                    let hz = metric.parse::<f64>().ok()?;
                    t.components
                        .iter()
                        .find(|c| (c.hz - hz).abs() < 1e-8)
                        .map(|c| c.relative_db)
                }
            }),
            "Alias" => folds.as_ref().and_then(|t| {
                let order = metric.parse::<usize>().ok()?;
                t.folds
                    .iter()
                    .find(|c| c.order == order)
                    .map(|c| c.relative_db)
            }),
            _ => None,
        };
        let actual = v.and_then(as_number);
        let truth = c[9].parse::<f64>().ok();
        let dense = c[8].parse::<f64>().ok();
        let error = actual.zip(truth).map(|(a, b)| (a - b).abs());
        // Retain nonunique fold/unsupported semantics, no numeric qualification
        // based only on a folded bin. No quiet receipt means THD+N floor remains distinct.
        let ambiguous = dense.is_none() && truth.is_some()
            || family == "Alias"
            || family == "HarmonicsOS"
            || family == "TruePeakPair"
            || family == "LowModulation";
        let status = if ambiguous || v.is_none() {
            "UNRESOLVED"
        } else if (truth.is_none() && actual.is_none()) || error.is_some_and(|e| e <= 0.1) {
            "PASS"
        } else {
            "FAIL"
        };
        failed += usize::from(status == "FAIL");
        unresolved += usize::from(status == "UNRESOLVED");
        writeln!(
            out,
            "{}\t{}\t{}\t{v:?}\t{}\t{status}",
            c[..12].join("\t"),
            actual.map(|x| format!("{x:.17e}")).unwrap_or_default(),
            actual
                .map(|x| format!("{:016x}", x.to_bits()))
                .unwrap_or_default(),
            error.map(|x| format!("{x:.17e}")).unwrap_or_default()
        )
        .unwrap();
    }
    assert!(rows > 0);
    out.flush().unwrap();
    println!("DISTORTION rows={rows} fail={failed} unresolved={unresolved}");
    assert_eq!(failed + unresolved, 0);
}

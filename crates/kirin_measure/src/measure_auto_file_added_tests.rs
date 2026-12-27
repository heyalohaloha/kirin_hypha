//! The saved form of the added frequencies, and one sample of each AUTO file.
//! The sample's gains are the formula of a +6 dB, Q 1, 1 kHz peak at 48 kHz.
use super::*;

const FS: f64 = 48_000.;
const ADDED: [f64; 6] = [13000., 16500., 17500., 18500., 19000., 20700.];

fn formula(hz: f64) -> f64 {
    let (a, w0) = (10f64.powf(6. / 40.), std::f64::consts::TAU * 1000. / FS);
    let (al, w) = (w0.sin() / 2., std::f64::consts::TAU * hz / FS);
    let power = |b: [f64; 3]| {
        let re = b[0] + b[1] * w.cos() + b[2] * (2. * w).cos();
        let im = b[1] * w.sin() + b[2] * (2. * w).sin();
        re * re + im * im
    };
    let num = [1. + al * a, -2. * w0.cos(), 1. - al * a];
    let den = [1. + al / a, -2. * w0.cos(), 1. - al / a];
    10. * (power(num) / power(den)).log10()
}

fn line(frequencies: &[f64]) -> Curve {
    Curve {
        row: None,
        ordinal: 1,
        plan_id: 91,
        trial: 502,
        reference: "H1".into(),
        band: "L".into(),
        unit: "dB".into(),
        delta_unit: None,
        axis: "Hz",
        basis: "aligned",
        bins: frequencies
            .iter()
            .map(|&nominal| {
                let x = (nominal * 131_072. / FS).round() * FS / 131_072.;
                Bin {
                    x,
                    pre: None,
                    post: Some(formula(x)),
                    delta: None,
                    low: None,
                    high: None,
                    state: State::Measured,
                    reason: String::new(),
                }
            })
            .collect(),
    }
}

fn saved(context: &RunContext, curves: &[&Curve], added: &[&Curve]) -> Export {
    let cells = [Cell::Single(Family::Sweep)];
    let mut completed = BTreeMap::new();
    completed.insert(1, observation(cells[0], 3));
    encode(
        Snapshot {
            schema: "hypha.auto.v2",
            context,
            plan: &cells,
            completed: &completed,
            unavailable: &BTreeMap::new(),
            stopped: true,
            end: None,
        },
        "sample",
        1_000,
        &BTreeMap::new(),
        curves,
        added,
    )
    .unwrap()
}

#[test]
fn added_frequencies_are_a_list_of_their_own_after_everything_else() {
    let mut context = context();
    context.resumed_runs.clear();
    let main = line(&[
        20., 100., 1000., 4000., 8000., 10000., 12500., 16000., 20000.,
    ]);
    let added = line(&ADDED);
    let before = saved(&context, &[&main], &[]);
    let after = saved(&context, &[&main], &[&added]);
    let read = |e: &Export| serde_json::from_slice::<serde_json::Value>(&e.json).unwrap();
    let (old, new) = (read(&before), read(&after));
    assert!(old.get("added_curves").is_none());
    let mut without = new.clone();
    without.as_object_mut().unwrap().remove("added_curves");
    assert_eq!(without, old, "nothing but the new field");
    for name in [
        "ordinal",
        "plan_id",
        "trial",
        "reference",
        "band",
        "unit",
        "delta_unit",
        "axis",
        "basis",
    ] {
        assert_eq!(
            new["added_curves"][0][name], new["curves"][0][name],
            "{name}"
        );
    }
    // Every earlier row is unchanged but for the identity of the file.
    let (a, b) = (strict(&before.csv), strict(&after.csv));
    assert_eq!(b.len(), a.len() + ADDED.len());
    for (x, y) in a.iter().zip(&b) {
        assert_eq!(x[1..], y[1..]);
    }
    for row in &b[a.len()..] {
        assert_eq!(row[9], "plot_added");
        assert_eq!(row.len(), b[0].len());
        assert_eq!(row[14], "1");
    }
    if let Ok(dir) = std::env::var("C1_SAMPLE_DIR") {
        std::fs::write(format!("{dir}/auto-sample.hyphameasure"), &after.json).unwrap();
        std::fs::write(format!("{dir}/auto-sample.csv"), &after.csv).unwrap();
        std::fs::write(
            format!("{dir}/auto-sample-before.hyphameasure"),
            &before.json,
        )
        .unwrap();
        std::fs::write(format!("{dir}/auto-sample-before.csv"), &before.csv).unwrap();
    }
}

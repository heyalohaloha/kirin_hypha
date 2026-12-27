//! The whole FULL list through the product path, saved part by part into the
//! same journal POST uses, with the rows of the three low takes read back.
use super::*;
#[path = "measure_signal_product_one_press_tests.rs"]
mod one_press;

/// (kind, name, state, value) of every row the low takes saved.
type Row = (u32, &'static str, String, Option<f64>);

fn full_list(fx: Option<window::Fx>) -> Vec<Row> {
    let mut daw = Daw::new();
    (daw.full, daw.fx) = (true, fx);
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    let (mut journal, mut found, mut last) = (None, Vec::new(), (0, 0));
    for index in 0..20_000 {
        daw.take(&mut owner, &at, None);
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        let phase = &mut owner.product.as_mut().unwrap().phase;
        let finished = phase.report.is_some_and(|r| r.finished == 1);
        if let Some(packet) = phase.file_part.take() {
            let (part, receipt) = *packet;
            let journal = journal.get_or_insert_with(|| part.begin().expect("first part"));
            last = (receipt.ordinal, receipt.total);
            if matches!(receipt.kind, 45..=47) {
                found.extend(
                    receipt
                        .metrics
                        .iter()
                        .map(|m| (receipt.kind, m.name, format!("{:?}", m.state), m.value)),
                );
            }
            assert!(
                journal.append(part, receipt).is_some(),
                "take {index}: {last:?}"
            );
        }
        if finished {
            assert!(following.is_none());
            let saved = journal.unwrap().export("low takes", 1, &[]).unwrap();
            assert!(saved.csv.contains(",low_harmonics,dBc,"));
            assert!(saved.csv.contains(",high_band_modulation,dB,"));
            assert!(saved.csv.contains(",low_release,ms,"));
            println!("ordinals {last:?}, json {} bytes", saved.json.len());
            return found;
        }
        owner = following.unwrap_or_else(|| panic!("take {index}: AUTO stopped at {last:?}"));
        at = next;
    }
    panic!("the list did not finish");
}

#[test]
#[ignore = "the whole FULL list twice: run with --release"]
fn the_full_list_saves_the_rows_of_the_three_low_takes() {
    let saturate: window::Fx = Box::new(|[l, r]| [(2. * l).tanh() / 2., (2. * r).tanh() / 2.]);
    for (name, fx) in [("through", None), ("tanh", Some(saturate))] {
        let rows = full_list(fx);
        for row in &rows {
            println!("{name} {row:?}");
        }
        assert_eq!(
            rows.iter().map(|r| (r.0, r.1)).collect::<Vec<_>>(),
            [
                (45, "low_harmonics"),
                (46, "high_band_modulation"),
                (47, "low_attack_and_release"),
                (47, "low_release"),
            ],
            "{name}"
        );
    }
}

#[path = "measure_numbers1_counter_tests.rs"]
mod numbers1;

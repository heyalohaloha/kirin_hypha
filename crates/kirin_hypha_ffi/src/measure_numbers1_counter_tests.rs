//! Numbers audit 1, counter-example 2: a linear dry/wet path,
//! y[n] = 0.8 x[n] + 0.2 x[n-1], through the whole FULL list. It adds no
//! harmonic, no intermodulation and no fold, so none of those may be a value.
use super::*;

fn dry_wet() -> window::Fx {
    let mut before = [0_f32; 2];
    Box::new(move |x: [f32; 2]| {
        let out = [0, 1].map(|c| 0.8 * x[c] + 0.2 * before[c]);
        before = x;
        out
    })
}

#[test]
#[ignore = "the whole FULL list: run with --release"]
fn numbers1_counter_02_dry_wet_full_list() {
    let mut daw = Daw::new();
    (daw.full, daw.fx) = (true, Some(dry_wet()));
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    let mut rows = 0;
    for index in 0..20_000 {
        daw.take(&mut owner, &at, None);
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        let phase = &mut owner.product.as_mut().unwrap().phase;
        let finished = phase.report.is_some_and(|r| r.finished == 1);
        if let Some(packet) = phase.file_part.take() {
            let (_, receipt) = *packet;
            for m in receipt.metrics.iter() {
                println!(
                    "NUM1F\t{}\t{}\t{}\t{:?}\t{:?}\t{:?}",
                    receipt.ordinal, receipt.kind, m.name, m.state, m.value, m.basis
                );
                rows += 1;
            }
        }
        if finished {
            println!("NUM1F_END\t{rows}");
            return;
        }
        owner = following.unwrap_or_else(|| panic!("take {index}: AUTO stopped"));
        at = next;
    }
    panic!("the list did not finish");
}

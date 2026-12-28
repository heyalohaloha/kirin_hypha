//! The sweep's added frequencies through a whole AUTO: they arrive with the
//! response report and with the pink report after it, on QUICK and on FULL, and
//! are read by their own function beside the 31 rows.
use super::*;

#[allow(improper_ctypes)] // opaque pointer, never read across the boundary
extern "C" {
    fn kirin_hypha_product_added_points(
        owner: *const KirinSignalTrialOwner,
        output: *mut u8,
        version: u32,
        bytes: u32,
    ) -> u8;
}

/// The layout of ProductAddedPointsApi.h: 16 bytes, five words, six rows of 11.
fn read(owner: &KirinSignalTrialOwner) -> Option<Vec<[f64; 11]>> {
    let mut raw = [0_u64; (16 + 40 + 6 * 11 * 8) / 8];
    let bytes = std::mem::size_of_val(&raw) as u32;
    let out = raw.as_mut_ptr().cast::<u8>();
    unsafe {
        assert_eq!(
            kirin_hypha_product_added_points(owner, out, 1, bytes - 8),
            0
        );
        assert_eq!(kirin_hypha_product_added_points(owner, out, 2, bytes), 0);
        if kirin_hypha_product_added_points(owner, out, 1, bytes) == 0 {
            return None;
        }
    }
    let report = owner.product.as_ref()?.phase.report.as_ref()?;
    assert_eq!(
        &raw[2..7],
        &[
            report.run,
            report.session,
            report.generation,
            report.plan,
            report.receipt
        ]
    );
    let rows: Vec<f64> = raw[7..].iter().map(|&v| f64::from_bits(v)).collect();
    Some(rows.as_chunks::<11>().0.to_vec())
}

/// (report kind, rows) of every report up to the first pink after a response.
fn walk(full: bool, fx: Chain) -> Vec<(u32, Option<Vec<[f64; 11]>>)> {
    let mut daw = Daw::new();
    (daw.fx, daw.full) = (Some(fx), full);
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    let mut seen: Vec<(u32, Option<Vec<[f64; 11]>>)> = Vec::new();
    for _ in 0..200 {
        assert!(returned(&mut daw, &mut owner, &at), "not returned");
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(r) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            let kind = r.kind;
            let done = kind == 13 && seen.iter().any(|(k, _)| *k == 23);
            seen.push((kind, read(&owner)));
            if done {
                return seen;
            }
        }
        owner = following.expect("AUTO stopped before the sweep");
        at = next;
    }
    panic!("no sweep and pink report");
}

#[test]
fn an_auto_sweep_and_its_pink_carry_the_added_frequencies() {
    for (name, full, fx) in [
        ("quick", false, each(|x| 0.5 * x)),
        ("full", true, each(|x| 0.5 * x)),
        (
            "unequal sides",
            false,
            // A muted side never returns both ports in this harness.
            Box::new(|[l, r]: [f32; 2]| [0.5 * l, 0.25 * r]) as Chain,
        ),
    ] {
        for (kind, rows) in walk(full, fx) {
            if kind != 23 && kind != 13 {
                assert!(rows.is_none(), "{name}: kind {kind} has added rows");
                continue;
            }
            let rows = rows.unwrap_or_else(|| panic!("{name}: kind {kind} has none"));
            // A sweep row with a value has flag 2, a coherence one flag 16.
            let line = if kind == 23 { 2 } else { 16 };
            let given = rows.iter().filter(|r| r[0] as u32 & line != 0).count();
            println!("C1AUTO\t{name}\t{kind}\tgiven {given}/6");
            if name != "unequal sides" {
                // The pink range ends below 20.7 kHz: no coherence there.
                let above = rows.iter().filter(|r| r[1] > 20_100.).count();
                let expected = if kind == 23 { 6 } else { 6 - above };
                assert_eq!(given, expected, "{name} {kind} {rows:?}");
            }
            if kind == 23 && name != "unequal sides" {
                for row in &rows {
                    let half = 20. * 0.5_f64.log10();
                    assert!((row[7] - half).abs() < 0.01, "{name} {row:?}");
                }
            }
        }
    }
}

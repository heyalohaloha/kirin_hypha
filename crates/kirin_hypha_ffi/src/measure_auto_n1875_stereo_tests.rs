// Native product receipt harness. No hardware or product changes.
use super::*;
fn asym(kind: usize, rate: u32) -> window::Fx {
    let mut delay = VecDeque::from(vec![0f32; (rate / 1000) as usize]);
    let mut previous_m = 0f32;
    Box::new(move |[l, r]| match kind {
        0 => [l * 10f32.powf(3. / 20.), r],
        1 => {
            delay.push_back(r);
            [l, delay.pop_front().unwrap()]
        }
        2 => [l, -r],
        3 => {
            let m = (l + r) * 0.5;
            let s = (l - r) * 0.5;
            let filtered = 0.75 * m + 0.25 * previous_m;
            previous_m = m;
            [filtered + s, filtered - s]
        }
        4 => {
            let m = (l + r) * 0.5;
            let s = (l - r) * 0.5;
            let compressed = if s.abs() <= 0.1 {
                s
            } else {
                s.signum() * (0.1 + (s.abs() - 0.1) * 0.25)
            };
            [m + compressed, m - compressed]
        }
        5 => [r, l],
        6 => [l, 0.],
        7 => [0., r],
        _ => unreachable!(),
    })
}
#[test]
#[ignore = "full native stopped AUTO QUICK asymmetric matrix; supervisor only"]
fn n1875_stereo_asymmetric_receipts_and_saved_34_items() {
    let mut incomplete = 0;
    for rate in [48000u32, 96000] {
        for kind in 0..8 {
            let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                DAW_RATE.set(rate);
                let row = CUBASE_WIN;
                let mut d = daw(row);
                d.fx = Some(asym(kind, rate));
                d.render = i64::from(rate);
                // Exact same recipe seed; unique POST instance per independent test.
                let mut a = at(
                    row,
                    &format!("{:08x}", 0x18750000 + rate + kind as u32),
                    300000,
                );
                a.pair.pre.host.rate = rate;
                a.pair.post.host.rate = rate;
                let (mut owner, mut spec, _) = ladder_into_body(&mut d, a, 1, None);
                let mut journal = None;
                let mut count = 0;
                let mut reported = std::collections::BTreeSet::new();
                loop {
                    d.take(&mut owner, &spec, None);
                    heard(&mut owner, &spec);
                    let next = successor(&spec);
                    let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
                    let latest = owner.product.as_ref().unwrap().phase.report;
                    if let Some(report) = latest.as_ref() {
                        count += 1;
                        assert!(reported.insert(report.ordinal), "one report per item");
                        println!(
                            "N1875\t{rate}\t{kind}\t{}\t{}\t{}\t{}",
                            report.ordinal,
                            report.kind,
                            report.value.to_bits(),
                            report.finished
                        );
                        save(&mut owner, &mut journal);
                        if report.finished == 1 {
                            assert!(following.is_none());
                            break;
                        }
                    }
                    assert!(count <= 34);
                    owner = following.expect("AUTO returned before complete");
                    spec = next;
                }
                let saved = journal.unwrap().export("N1875", 1, &[]).unwrap();
                let parsed: serde_json::Value = serde_json::from_slice(&saved.json).unwrap();
                // 34 項目のうち、1（安全の確かめ）と 34（処理の時間）は report を作らない。
                assert_eq!(count, 32);
                assert_eq!(reported, (2u32..=33).collect(), "items with a report");
                // 全部の項目は、値がある側か値が無い理由の側の、どちらか一方に残る。
                let keys = |name: &str| -> Vec<u32> {
                    let map = parsed[name].as_object().expect(name);
                    map.keys().map(|k| k.parse().expect("ordinal")).collect()
                };
                let mut settled = keys("completed");
                settled.extend(keys("unavailable"));
                settled.sort_unstable();
                assert_eq!(
                    settled,
                    (1u32..=34).collect::<Vec<_>>(),
                    "completed + unavailable"
                );
                // Raw output preserves actual states, recipe channel, metric/curve basis and
                // missing reasons. A missing or failed safety trial is not a measured zero.
                println!(
                    "N1875_JSON\t{rate}\t{kind}\t{}",
                    serde_json::to_string(&parsed).unwrap()
                );
                for row in saved.csv.lines() {
                    println!("N1875_CSV\t{rate}\t{kind}\t{row}");
                }
            }));
            if let Err(err) = result {
                let description = err
                    .downcast_ref::<String>()
                    .map(String::as_str)
                    .or_else(|| err.downcast_ref::<&str>().copied())
                    .unwrap_or("unknown");
                eprintln!("N1875_INCOMPLETE\t{rate}\t{kind}\t{description}");
                incomplete += 1;
            }
        }
    }
    assert_eq!(
        incomplete, 0,
        "uncompleted trials are not credited; retain safety reasons"
    );
}

#[path = "measure_auto_missing_return_tests.rs"]
mod missing_return;

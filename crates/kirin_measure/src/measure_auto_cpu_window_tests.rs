use super::*;

#[test]
fn processing_load_short_but_complete_window_reaches_normal_auto_file() {
    use crate::measure_auto_inventory::session::bundle::file::{Cursor, Receipt};
    let mut s = session_for_buffer(21, 2048);
    accept(&mut s, 1);
    accept(&mut s, 2);
    skip_to(&mut s, PINK);
    let pink = accept(&mut s, 7);
    assert_eq!(pink.recipe.frames.get(), 192000);
    skip_to(&mut s, CPU);
    let owner = s.context.ticket;
    // The CPU item; only the three low takes follow it.
    let ordinal = s.cursor as u32 + 1;
    assert_eq!(ordinal as usize + 3, s.counts().1);
    let mut timing = load();
    timing.frames = 2048;
    timing.median_budget_percent = 100. * timing.median_ms / (2048. / 48.);
    timing.p99_budget_percent = 100. * timing.p99_ms / (2048. / 48.);
    // 192000 frames of pink behind the 4096 frame sync marker: 95 blocks.
    for incomplete in [93, 94, 96, 200] {
        timing.observations = incomplete;
        assert_eq!(
            s.accept_load(owner, ordinal, pink.point, id(9), timing, 196_096),
            Rejected
        );
        assert_eq!(s.next_cell(), Some(CPU));
    }
    timing.observations = 95;
    for foreign in [191_999, 196_097 + 2048] {
        assert_eq!(
            s.accept_load(owner, ordinal, pink.point, id(9), timing, foreign),
            Rejected
        );
    }
    assert_eq!(
        s.accept_load(owner, ordinal, pink.point, id(9), timing, 196_096),
        More
    );
    let (measured, total) = s.counts();
    let part = Cursor::default().collect(&s).unwrap();
    let mut file = part.begin().unwrap();
    let pink_receipt = Receipt {
        session: 21,
        ordinal: pink.point.ordinal,
        plan_id: pink.recipe.plan.get(),
        pair_epoch: 101,
        stage_run: 9,
        last_take: 9,
        digest: pink.recipe.program_digest,
        measured: measured as u32,
        missing: (ordinal as usize - measured) as u32,
        total: total as u32,
        finished: false,
        kind: 13,
        qualifier: 0,
        limited_floor: false,
        lag_samples: vec![4.; 3],
        sweep_alignment_samples: None,
        metrics: vec![],
    };
    assert!(file.append(part, pink_receipt).is_some());
    let saved = file.export("Fixture complete CPU window", 1, &[]).unwrap();
    let payload: serde_json::Value = serde_json::from_slice(&saved.json).unwrap();
    let key = ordinal.to_string();
    let cpu = &payload["completed"][key.as_str()];
    assert_eq!(cpu["values"][4].as_f64(), Some(95.));
    assert_eq!(cpu["values"][0].as_f64(), Some(0.5));
    assert_eq!(cpu["evidence"].as_array().unwrap().len(), 1);
    // Five numbers on the screen and in both files: the item was measured, and says so.
    assert_eq!(payload["states"][ordinal as usize - 1], "measured");
    assert!(saved.csv.contains(",observations,count,95,"));
    assert!(saved.csv.contains(",median,ms,0.5,"));
    // Check the complete CPU projection, not two sample values or substring identity.
    use sha2::{Digest, Sha256};
    let digest = format!(":{:x}", Sha256::digest(&saved.json));
    let header: Vec<_> = saved.csv.lines().next().unwrap().split(',').collect();
    let csv_rows: Vec<Vec<&str>> = saved
        .csv
        .lines()
        .skip(1)
        .map(|line| line.split(',').collect())
        .collect();
    for row in &csv_rows {
        assert_eq!(row.len(), header.len());
        assert!(
            row[0].ends_with(digest.as_str()),
            "CSV must identify the exact JSON bytes"
        );
    }
    let rows: Vec<_> = csv_rows
        .iter()
        .filter(|row| row[1] == key.as_str())
        .collect();
    let expected = [
        ("median", "ms"),
        ("p99", "ms"),
        ("median_budget", "percent"),
        ("p99_budget", "percent"),
        ("observations", "count"),
    ];
    assert_eq!(rows.len(), expected.len());
    for (i, (metric, unit)) in expected.into_iter().enumerate() {
        let row = rows.iter().find(|row| row[9] == metric).unwrap();
        assert_eq!(row[10], unit);
        assert_eq!(row[8], "measured");
        assert_eq!(row[11].parse::<f64>().ok(), cpu["values"][i].as_f64());
        assert!(!row[11].is_empty());
    }
}

#[test]
fn cpu_cited_from_an_earlier_trial_keeps_that_run() {
    use crate::measure_auto_inventory::session::bundle::file::{Cursor, Receipt};
    let mut s = session_for_buffer(21, 2048);
    accept(&mut s, 1);
    accept(&mut s, 2);
    skip_to(&mut s, PINK);
    let pink = accept(&mut s, 7);
    let mut cursor = Cursor::default();
    // Plan, take and digest are those of the pink capture, which CPU cites.
    let receipt = |s: &AutoSession, ordinal: u32| {
        let o = &s.completed[&pink.point.ordinal];
        let (measured, total) = s.counts();
        Receipt {
            session: 21,
            ordinal,
            plan_id: o.recipe.plan.get(),
            pair_epoch: 101,
            stage_run: 9,
            last_take: o.receipts.last().unwrap().get(),
            digest: o.recipe.program_digest,
            measured: measured as u32,
            missing: (s.passed() - measured) as u32,
            total: total as u32,
            finished: s.passed() == total,
            kind: 13,
            qualifier: 0,
            limited_floor: false,
            lag_samples: vec![4.; o.receipts.len()],
            sweep_alignment_samples: None,
            metrics: vec![],
        }
    };
    let first = cursor.collect(&s).unwrap();
    let mut file = first.begin().unwrap();
    assert!(file
        .append(first, receipt(&s, pink.point.ordinal))
        .is_some());
    skip_to(&mut s, CPU);
    let (owner, ordinal) = (s.context.ticket, s.passed() as u32 + 1);
    let mut timing = load();
    timing.frames = 2048;
    timing.median_budget_percent = 100. * timing.median_ms / (2048. / 48.);
    timing.p99_budget_percent = 100. * timing.p99_ms / (2048. / 48.);
    timing.observations = 95; // the whole written take: 196 096 frames at 2048
    assert_ne!(
        s.accept_load(owner, ordinal, pink.point, id(9), timing, 196_096),
        Advance::Rejected
    );
    let later = cursor.collect(&s).unwrap().in_trial(521);
    assert!(file.append(later, receipt(&s, ordinal - 1)).is_some());
    let saved = file.export("continued", 1, &[]).unwrap();
    let json: serde_json::Value = serde_json::from_slice(&saved.json).unwrap();
    assert_eq!(json["context"]["run"], 521);
    assert_eq!(
        json["context"]["resumed_runs"],
        serde_json::json!([{ "run": 21, "pair_epoch": 101 }])
    );
    assert_eq!(
        json["completed"][ordinal.to_string()]["evidence"][0]["point"]["run"],
        21
    );
    assert_eq!(json["reports"][(ordinal - 1).to_string()]["session"], 521);
    assert_eq!(
        json["reports"][pink.point.ordinal.to_string()]["session"],
        21
    );
    let header = saved.csv.lines().next().unwrap().split(',').count();
    let row = saved.csv.lines().nth(1).unwrap();
    assert!(row.contains(",control,resumed_runs,count,1,"), "{row}");
    assert_eq!(row.split(',').count(), header);
}

/// Every block of the written take arrived: the point is taken at every rate
/// and buffer the product measures.
#[test]
fn processing_load_counts_the_same_written_take_at_every_rate_and_buffer() {
    use crate::measure_processing_load::auto_cpu_expected_blocks;
    for rate in [44_100_u32, 48_000, 96_000] {
        for buffer in [32_u32, 64, 128, 256, 512, 1024, 2048] {
            let mut context = session_for_buffer(21, buffer).context.clone();
            context.sample_rate = rate;
            let mut s = begin_auto(context, AutoPlan::Full).unwrap();
            accept(&mut s, 1);
            accept(&mut s, 2);
            skip_to(&mut s, PINK);
            let pink = accept(&mut s, 7);
            assert_eq!(pink.recipe.frames.get(), 4 * u64::from(rate));
            skip_to(&mut s, CPU);
            let owner = s.context.ticket;
            let ordinal = s.passed() as u32 + 1;
            let written = pink.recipe.frames.get() + 4096;
            let mut timing = load();
            timing.frames = buffer;
            timing.sample_rate_hz = rate;
            timing.observations = auto_cpu_expected_blocks(written, buffer).unwrap();
            assert_eq!(
                s.accept_load(owner, ordinal, pink.point, id(9), timing, written),
                if buffer == 32 { Rejected } else { More },
                "{rate} {buffer}"
            );
        }
    }
}

#[test]
fn a_sync_majority_is_not_a_body_cpu_measurement() {
    let mut s = session_for_buffer(21, 32);
    accept(&mut s, 1);
    accept(&mut s, 2);
    skip_to(&mut s, PINK);
    let pink = accept(&mut s, 7);
    skip_to(&mut s, CPU);
    let owner = s.context.ticket;
    let ordinal = s.passed() as u32 + 1;
    let mut timing = load();
    timing.frames = 32;
    timing.observations = 200;
    let body = pink.recipe.frames.get();
    assert_eq!(
        s.accept_load(owner, ordinal, pink.point, id(9), timing, body + 3232),
        Rejected
    );
    assert_eq!(s.next_cell(), Some(CPU));
    assert_eq!(
        s.accept_load(owner, ordinal, pink.point, id(9), timing, body + 3200),
        More
    );
}

#[test]
fn n1868_auto_json_and_csv_preserve_floor_and_exact_upper_bound() {
    use crate::measure_auto_inventory::session::bundle::file::{Cursor, Metric, Receipt};
    use crate::measure_presentation::MeasureState;
    let bound = -132.4512345678901_f64;
    let mut s = at(THDN);
    let t = accept(&mut s, 7);
    let (measured, total) = s.counts();
    let part = Cursor::default().collect(&s).unwrap();
    let mut file = part.begin().unwrap();
    let report = Receipt {
        session: 21,
        ordinal: t.point.ordinal,
        plan_id: t.recipe.plan.get(),
        pair_epoch: 101,
        stage_run: 9,
        last_take: 9,
        digest: t.recipe.program_digest,
        measured: measured as u32,
        missing: (s.passed() - measured) as u32,
        total: total as u32,
        finished: s.passed() == total,
        kind: 30,
        qualifier: 3,
        limited_floor: false,
        lag_samples: vec![4.; 3],
        sweep_alignment_samples: None,
        metrics: vec![
            Metric {
                name: "thdn",
                unit: "dB",
                value: None,
                spread: None,
                range: None,
                basis: "aligned",
                state: MeasureState::BelowFloor,
            },
            Metric {
                name: "thdn_at_most",
                unit: "dB",
                value: Some(bound),
                spread: None,
                range: None,
                basis: "upper limit: the true distortion is no higher than this",
                state: MeasureState::Measured,
            },
        ],
    };
    assert!(file.append(part, report).is_some());
    let saved = file.export("TEST ONLY N1868 upper limit", 1, &[]).unwrap();
    let json: serde_json::Value = serde_json::from_slice(&saved.json).unwrap();
    let rows = json["reports"][t.point.ordinal.to_string()]["metrics"]
        .as_array()
        .unwrap();
    assert_eq!(rows[0]["state"], "below_floor");
    assert!(rows[0]["value"].is_null());
    assert_eq!(rows[1]["state"], "measured");
    assert_eq!(rows[1]["unit"], "dB");
    assert_eq!(
        rows[1]["value"].as_f64().unwrap().to_bits(),
        bound.to_bits()
    );
    let csv: Vec<_> = saved
        .csv
        .lines()
        .map(|r| r.split(',').collect::<Vec<_>>())
        .collect();
    let floor = csv.iter().find(|r| r.get(9) == Some(&"thdn")).unwrap();
    let limit = csv
        .iter()
        .find(|r| r.get(9) == Some(&"thdn_at_most"))
        .unwrap();
    assert_eq!(
        (&floor[8], &floor[10], &floor[11]),
        (&"below_floor", &"dB", &"")
    );
    assert_eq!((&limit[8], &limit[10]), (&"measured", &"dB"));
    assert_eq!(limit[11].parse::<f64>().unwrap().to_bits(), bound.to_bits());
}

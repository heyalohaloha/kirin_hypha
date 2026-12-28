// Included by measure_result_bundle.rs tests.
/// An item that was sent and could not be read is never shown as a value, and a
/// continued list does not measure it again unless its group was cut.
#[test]
fn an_unread_item_is_not_measured_in_the_file_and_is_counted_as_passed() {
    let mut s = session(23);
    let mut cursor = Cursor::default();
    accept(&mut s, 1);
    let first = accept(&mut s, 2);
    let mut point = first.clone();
    let part = cursor.collect(&s).unwrap();
    let mut file = part.begin().unwrap();
    file.append(part, first).unwrap();
    // The next item is sent and cannot be read: the same call the product makes.
    let run = s.context.run;
    let recipe = resolve_cell(s.next_cell().unwrap(), 48000, id(91), run.get(), 0.)
        .unwrap()
        .recipe;
    let ticket = s.next_recipe(recipe).unwrap();
    let unread = ticket.point.ordinal;
    point.ordinal = unread;
    point.last_take += 3;
    point.stage_run += 3;
    point.kind = 48;
    point.lag_samples.clear(); // nothing was read, so the product sends no observation
    point.metrics.clear();
    point.missing = 1;
    assert_eq!(s.unavailable(&ticket, "NOT MEASURED".into()), Advance::More);
    let part = cursor.collect(&s).unwrap();
    file.append(part, point)
        .expect("the unread item joins the file");
    // The file keeps growing after it.
    let next = accept(&mut s, 9);
    let part = cursor.collect(&s).unwrap();
    let mut next = next;
    next.missing = 1;
    file.append(part, next)
        .expect("the items after it join too");
    let data = file.export("pair", 1, &[]).unwrap();
    let doc: serde_json::Value = serde_json::from_slice(&data.json).unwrap();
    let key = unread.to_string();
    assert_eq!(doc["unavailable"][&key], "NOT MEASURED");
    assert!(doc["completed"].get(&key).is_none());
    assert_eq!(doc["states"][unread as usize - 1], "not_measured");
    assert!(doc["reports"][&key]["metrics"]
        .as_array()
        .unwrap()
        .is_empty());
    assert!(doc["curves"]
        .as_array()
        .unwrap()
        .iter()
        .all(|c| c["ordinal"] != unread));
    let rows: Vec<_> = data
        .csv
        .lines()
        .filter(|line| line.split(',').nth(1) == Some(key.as_str()))
        .collect();
    assert_eq!(rows.len(), 1);
    assert!(rows[0].contains(",not_measured,"));
    // reason（25 列目）にだけ理由が入り、channel（N1875 の最後の列）は値が無いので空。
    let cols: Vec<_> = rows[0].split(',').collect();
    assert_eq!(cols.len(), 26, "{}", rows[0]);
    assert!(cols[9..24].iter().all(|c| c.is_empty()), "{}", rows[0]);
    assert_eq!(&cols[24..], ["NOT MEASURED", ""], "{}", rows[0]);
    // Passed, so a continued list and a restored backup start after it.
    assert_eq!(file.passed(), unread as usize + 1);
    let passed = s.passed();
    s.stop();
    let mut copy = s.clone();
    copy.resume();
    assert_eq!(copy.passed(), passed);
}

#[test]
fn clock_unstable_sweep_keeps_reason_and_empty_values_in_journal() {
    for qualifier in [2, 3] {
        let mut s = session(23);
        let mut cursor = Cursor::default();
        accept(&mut s, 1);
        let first = accept(&mut s, 2);
        let mut point = first.clone();
        let part = cursor.collect(&s).unwrap();
        let mut file = part.begin().unwrap();
        file.append(part, first).unwrap();
        let run = s.context.run;
        let recipe = resolve_cell(s.next_cell().unwrap(), 48000, id(91), run.get(), 0.)
            .unwrap()
            .recipe;
        let ticket = s.next_recipe(recipe).unwrap();
        let unread = ticket.point.ordinal;
        point.ordinal = unread;
        point.last_take += 3;
        point.stage_run += 3;
        point.kind = 24;
        point.qualifier = qualifier;
        point.lag_samples.clear();
        point.metrics.clear();
        point.missing = 1;
        assert_eq!(
            s.unavailable(&ticket, "DELAY UNSTABLE".into()),
            Advance::More
        );
        file.append(cursor.collect(&s).unwrap(), point).unwrap();
        let a = file.export("pair", 1, &[]).unwrap();
        let b = file.export("pair", 1, &[]).unwrap();
        assert_eq!(a.json, b.json);
        assert_eq!(a.csv, b.csv);
        let doc: serde_json::Value = serde_json::from_slice(&a.json).unwrap();
        let key = unread.to_string();
        assert_eq!(doc["unavailable"][&key], "DELAY UNSTABLE");
        assert_eq!(doc["states"][unread as usize - 1], "delay_unstable");
        assert_eq!(doc["reports"][&key]["qualifier"], qualifier);
        assert!(doc["reports"][&key]["metrics"]
            .as_array()
            .unwrap()
            .is_empty());
        let row = a
            .csv
            .lines()
            .find(|line| line.split(',').nth(1) == Some(key.as_str()))
            .unwrap();
        let cols: Vec<_> = row.split(',').collect();
        assert_eq!(cols.len(), 26, "{row}");
        assert!(row.contains(",delay_unstable,"));
        assert!(cols[9..24].iter().all(|c| c.is_empty()), "{row}");
        assert_eq!(&cols[24..], ["DELAY UNSTABLE", ""], "{row}");
    }
}

/// reason（空）、channel の順で最後の 2 列。引用の無いどの行も見出しと同じ列の数。
fn assert_columns(csv: &str, metric: &[&str]) {
    let header: Vec<_> = csv.split("\r\n").next().unwrap().split(',').collect();
    assert_eq!(header.len(), 26);
    assert_eq!(&header[24..], ["reason", "channel"]);
    assert_eq!(metric.len(), header.len());
    assert_eq!(metric[24], "");
    for line in csv.split("\r\n").filter(|l| !l.is_empty() && !l.contains('"')) {
        assert_eq!(line.split(',').count(), header.len(), "{line}");
    }
}

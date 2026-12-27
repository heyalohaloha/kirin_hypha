// Included by measure_result_bundle.rs tests. The reason is an added field and one
// control row for a partial result; `hypha.auto.v2` readers see the rest as before.
#[test]
fn a_partial_file_says_why_it_stopped_and_changes_nothing_else() {
    let mut s = session(23);
    let mut cursor = Cursor::default();
    accept(&mut s, 1);
    let point = accept(&mut s, 2);
    let part = cursor.collect(&s).unwrap();
    let mut file = part.begin().unwrap();
    file.append(part, point).unwrap();
    let data = file.export("pair", 1, &[]).unwrap();
    let parse = |bytes: &[u8]| serde_json::from_slice::<serde_json::Value>(bytes).unwrap();
    assert!(parse(&data.json).get("end").is_none());
    assert!(!file.set_end("a,b", 3, 55, 0) && !file.set_end("", 3, 55, 0));
    assert!(file.set_end("evidence_stale", 3, 55, 0));
    let told = file.export("pair", 1, &[]).unwrap();
    let mut with = parse(&told.json);
    let end = with.as_object_mut().unwrap().remove("end").unwrap();
    assert_eq!(
        end,
        serde_json::json!({ "code": "evidence_stale", "item": 3, "seconds": 55 })
    );
    assert_eq!(with, parse(&data.json));
    let row = told
        .csv
        .lines()
        .find(|line| line.contains(",control,end_cause_evidence_stale,s,55,"))
        .expect("one row for the reason");
    assert_eq!(row.matches(',').count(), 25);
    assert_eq!(told.csv.lines().count(), data.csv.lines().count() + 1);
    assert!(file.set_end("pre_withheld", 3, 55, 640));
    let late = file.export("pair", 1, &[]).unwrap();
    assert_eq!(parse(&late.json)["end"]["widest_callback_ms"], 640);
    let row = late
        .csv
        .lines()
        .find(|line| line.contains(",control,end_widest_callback,ms,640,"))
        .expect("one row for the wait");
    assert_eq!(row.matches(',').count(), 25);
}

#[test]
fn rejected_rewind_cannot_erase_previous_stopped_file() {
    let mut s = session(551);
    let mut cursor = Cursor::default();
    accept(&mut s, 1);
    let r = accept(&mut s, 2);
    let part = cursor.collect(&s).unwrap();
    let mut journal = part.begin().unwrap();
    journal.append(part, r).unwrap();
    let before = journal.export("fixture", 1, &[]).unwrap();
    s.cursor = 1;
    s.completed.remove(&2);
    s.inflight = None;
    cursor.rewind(1);
    let mut next = accept(&mut s, 101);
    next.digest = [0; 32];
    let part = cursor.collect(&s).unwrap();
    assert!(journal.append(part, next).is_none());
    let after = journal.export("fixture", 1, &[]).unwrap();
    assert_eq!(before.json, after.json);
    assert_eq!(before.csv, after.csv);
}

#[test]
fn cursor_can_copy_again_after_discarding_refinements() {
    let mut s = session(552);
    let fixed = s.queue.len();
    s.queue.push(Cell::Single(Family::Cpu));
    let mut cursor = Cursor::default();
    accept(&mut s, 1);
    let r = accept(&mut s, 2);
    let part = cursor.collect(&s).unwrap();
    let mut journal = part.begin().unwrap();
    journal.append(part, r).unwrap();
    s.queue.truncate(fixed);
    s.completed.remove(&2);
    s.cursor = 1;
    s.inflight = None;
    cursor.rewind(1);
    let next = accept(&mut s, 101);
    let part = cursor
        .collect(&s)
        .expect("surviving plan prefix can be copied again");
    journal.append(part, next).unwrap();
    let saved = journal.export("fixture", 1, &[]).unwrap();
    let doc: Value = serde_json::from_slice(&saved.json).unwrap();
    assert_eq!(doc["plan"].as_array().unwrap().len(), fixed);
    assert_eq!(doc["reports"]["2"]["last_take"], 103);
}

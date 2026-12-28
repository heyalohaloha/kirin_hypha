#[derive(Serialize)]
struct Product<'a> {
    #[serde(flatten)]
    capture: Snapshot<'a>,
    measured_at_unix_ms: Option<u64>,
    pair_name: &'a str,
    condition_name: &'static str,
    judgment: Option<String>,
    reports: &'a BTreeMap<u32, Receipt>,
    states: Vec<State>,
    curves: &'a [&'a Curve],
    #[serde(flatten)]
    added: added_save::AddedBlock<'a>,
}

// One row of a drawn line. `number_in_list` counts inside its own list.
fn write_plot_row(
    csv: &mut String,
    identity: &str,
    metric: &str,
    number_in_list: usize,
    c: &Curve,
) -> Option<()> {
    for b in &c.bins {
        write!(
            csv,
            "{identity},{},{},,,,,,{},{metric},{},,,{},{},{},{},{},{},{},{},{},{},{}",
            c.ordinal,
            c.plan_id,
            text(word(b.state)),
            text(&c.unit),
            text(c.basis),
            number_in_list,
            b.x,
            number(b.pre),
            number(b.post),
            number(b.delta),
            number(b.low),
            number(b.high),
            text(c.axis),
            text(c.delta_unit.as_deref().unwrap_or_default()),
            number(c.row)
        )
        .ok()?;
        write_csv_reason(csv, &b.reason)?;
    }
    Some(())
}

// Every CSV text field goes through here (RFC 4180): a field holding a delimiter, a quote or
// a line break is quoted and its quotes are doubled. Other text and all numbers stay as before.
fn text(value: &str) -> Cow<'_, str> {
    if value.contains([',', '"', '\r', '\n']) {
        Cow::Owned(format!("\"{}\"", value.replace('"', "\"\"")))
    } else {
        Cow::Borrowed(value)
    }
}

// The last field of a row before the channel column.
fn write_csv_reason(csv: &mut String, reason: &str) -> Option<()> {
    csv.push(',');
    csv.push_str(&text(reason));
    csv.push_str("\r\n");
    Some(())
}

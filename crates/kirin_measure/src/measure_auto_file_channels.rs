// Non-RT CSV projection. JSON and the existing CSV bytes are left untouched.
use super::{Cell, Curve, Snapshot};
use crate::measure_auto_inventory::session::Family;

pub(super) fn selected_channel(cell: Cell, channels: u8) -> &'static str {
    if channels == 1 {
        return "MONO";
    }
    if channels != 2 {
        return "";
    }
    if cell == Cell::Single(Family::Right) {
        "R"
    } else {
        "L"
    }
}
pub(super) fn measured_channel(cell: Cell, channels: u8, metric: &str) -> &'static str {
    if matches!(cell, Cell::Single(Family::Cpu))
        || metric.starts_with("end_")
        || metric == "control"
    {
        return "";
    }
    if metric == "capture_gain" {
        return selected_channel(cell, channels);
    }
    if channels == 1 {
        return "MONO";
    }
    if channels != 2 {
        return "";
    }
    use self::Family::*;
    match cell {
        Cell::Single(Loudness) if metric == "loudness" => "LR_SUM",
        Cell::Single(Loudness | TruePeak | TruePeakPair) => "LR_MAX",
        Cell::Single(Left) => "L",
        Cell::Single(Right) => "R",
        Cell::Single(Mid) => "MID",
        Cell::Single(Side) => "SIDE",
        _ => "L",
    }
}
fn axis_name(axis: &str) -> &'static str {
    match axis {
        "L" => "L",
        "R" => "R",
        "M" => "MID",
        "S" => "SIDE",
        _ => "",
    }
}
fn curve_channel(c: &Curve, cell: Cell, channels: u8) -> &'static str {
    // A direct/cross matrix curve names its output after '>'; the difference
    // between two axes is neither a sum nor a maximum. Keep its existing reference.
    if matches!(
        cell,
        Cell::Single(Family::Left | Family::Right | Family::Mid | Family::Side)
    ) {
        return c.reference.split_once('>').map_or_else(
            || {
                if c.reference.starts_with("L-R ") {
                    "L-R"
                } else if c.reference.starts_with("M-S ") {
                    "M-S"
                } else {
                    ""
                }
            },
            |(_, to)| axis_name(to.split_whitespace().next().unwrap_or("")),
        );
    }
    measured_channel(
        cell,
        channels,
        if c.reference == "INTEGRATED" {
            "loudness"
        } else {
            "plot"
        },
    )
}
// RFC-style record boundaries: reason is an existing quoted field and may
// contain commas, double quotes, CR and LF. Preserve byte-for-byte old rows.
fn append_records(csv: &str, mut channel: impl FnMut(&str) -> &'static str) -> String {
    let b = csv.as_bytes();
    let mut out = String::with_capacity(csv.len());
    let mut start = 0;
    let mut quoted = false;
    let mut i = 0;
    while i < b.len() {
        if b[i] == b'"' {
            if quoted && b.get(i + 1) == Some(&b'"') {
                i += 2;
                continue;
            }
            quoted = !quoted;
        }
        if !quoted && b[i] == b'\r' && b.get(i + 1) == Some(&b'\n') {
            let row = &csv[start..i];
            out.push_str(row);
            out.push(',');
            out.push_str(channel(row));
            out.push_str("\r\n");
            i += 2;
            start = i;
            continue;
        }
        i += 1;
    }
    // Existing encoder always has CRLF, but do not discard an old partial row.
    if start < b.len() {
        let row = &csv[start..];
        out.push_str(row);
        out.push(',');
        out.push_str(channel(row));
    }
    out
}
// The fields of one record; a quoted field is one field and loses its quoting.
fn record_fields(row: &str) -> Vec<String> {
    let mut fields = vec![String::new()];
    let mut quoted = false;
    let mut chars = row.chars().peekable();
    while let Some(c) = chars.next() {
        let last = fields.len() - 1;
        match c {
            '"' if quoted && chars.peek() == Some(&'"') => {
                chars.next();
                fields[last].push('"');
            }
            '"' => quoted = !quoted,
            ',' if !quoted => fields.push(String::new()),
            _ => fields[last].push(c),
        }
    }
    fields
}
pub(super) fn append_channels(csv: &str, s: &Snapshot<'_>, curves: &[&Curve]) -> String {
    append_records(csv, |row| {
        let fields = record_fields(row);
        if fields.first().map(String::as_str) == Some("identity") {
            return "channel";
        }
        let Some(ordinal) = fields.get(1).and_then(|v| v.parse::<u32>().ok()) else {
            return "";
        };
        let Some(o) = s.completed.get(&ordinal) else {
            return "";
        };
        let metric = fields.get(9).map(String::as_str).unwrap_or_default();
        if metric == "plot" {
            let Some(c) = fields
                .get(14)
                .and_then(|v| v.parse::<usize>().ok())
                .and_then(|i| i.checked_sub(1))
                .and_then(|i| curves.get(i))
            else {
                return "";
            };
            if c.ordinal != ordinal {
                return "";
            }
            return curve_channel(c, o.recipe.cell, o.recipe.captured_channels);
        }
        measured_channel(o.recipe.cell, o.recipe.captured_channels, metric)
    })
}
/// The channel column of the added rows, from their own list.
pub(super) fn append_added_channels(rows: &str, s: &Snapshot<'_>, added: &[&Curve]) -> String {
    append_records(rows, |row| {
        let fields = record_fields(row);
        let index = fields.get(14).and_then(|v| v.parse::<usize>().ok());
        let Some(c) = index
            .and_then(|i| i.checked_sub(1))
            .and_then(|i| added.get(i))
        else {
            return "";
        };
        s.completed.get(&c.ordinal).map_or("", |o| {
            curve_channel(c, o.recipe.cell, o.recipe.captured_channels)
        })
    })
}
#[cfg(test)]
#[path = "measure_auto_file_channels_tests.rs"]
mod tests;

//! How the sweep's added frequencies are saved. This is the one place for their
//! form: a JSON list of their own and CSV rows after every other row, so the
//! rows, columns and order of what was saved before stay as they were.
use super::{channels, write_plot_row, Curve, Snapshot};
use serde::Serialize;

#[derive(Serialize)]
pub(super) struct AddedBlock<'a> {
    /// Absent from a file that has none.
    #[serde(skip_serializing_if = "none")]
    pub(super) added_curves: &'a [&'a Curve],
}

fn none(curves: &&[&Curve]) -> bool {
    curves.is_empty()
}

/// The last rows of the CSV. `curve` counts within `added_curves`.
pub(super) fn append_csv(
    csv: &mut String,
    identity: &str,
    s: &Snapshot<'_>,
    added: &[&Curve],
) -> Option<()> {
    let mut rows = String::new();
    for (i, c) in added.iter().enumerate() {
        write_plot_row(&mut rows, identity, "plot_added", i + 1, c)?;
    }
    csv.push_str(&channels::append_added_channels(&rows, s, added));
    Some(())
}

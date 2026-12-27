//! The DAW track name a PRE already publishes in `pre.json` (`meter_display.track_name`).
//!
//! Display guidance for the POST's PRE list only. It is never part of a candidate's identity,
//! pairing evidence or selection, and it is never logged or saved. Every call reads the current
//! file, so a renamed, cleared or removed PRE cannot leave an old name behind.

use std::path::Path;

/// `None` for an older PRE without the field, a withdrawn name, or a name that must not be shown.
pub fn published_pre_track_name(pre_json: &Path) -> Option<String> {
    let bytes = crate::pair_commit_budget::read_candidate(pre_json).ok()?;
    // Untyped on purpose: an unexpected shape of this optional field must neither drop the
    // candidate nor put the name into a parse error message.
    let snapshot: serde_json::Value = serde_json::from_slice(&bytes).ok()?;
    let display = snapshot.get("meter_display")?;
    if display.get("version")?.as_u64()? != 1 {
        return None;
    }
    shown_track_name(display.get("track_name")?.as_str()?)
}

/// The file is another process's output, so the writer's rules are applied again on reading,
/// plus the line separators and direction overrides that would disturb a one-line menu row.
fn shown_track_name(input: &str) -> Option<String> {
    let one_line: String = input
        .chars()
        .filter(|c| {
            !matches!(c, '\u{200e}' | '\u{200f}' | '\u{2028}'..='\u{202e}' | '\u{2066}'..='\u{2069}')
        })
        .collect();
    let name = crate::watch_link::sanitize_track_name(&one_line)?;
    let name = name.trim();
    (!name.is_empty()).then(|| name.to_owned())
}

#[cfg(test)]
#[path = "pre_track_name_tests.rs"]
mod tests;

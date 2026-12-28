//! Who is looking. Kirin OS refreshes `.watch_want/<pid>.json` once a second while it shows
//! Hypha, and removes it afterwards. Nothing else opens the high-rate part.
use std::{
    fs,
    io::Read,
    path::Path,
    time::{Duration, SystemTime},
};
use uuid::Uuid;

pub(super) const DIRECTORY: &str = ".watch_want";
/// A list of needles on screen follows within a quarter of a second.
pub(super) const LOOK_PERIOD: Duration = Duration::from_millis(250);
/// With nobody there, one look at an absent folder is all that happens.
pub(super) const IDLE_LOOK_PERIOD: Duration = Duration::from_millis(500);
const MAX_AGE: Duration = Duration::from_secs(3);
/// A clock that stepped back a little is not a reader from the future.
const MAX_AHEAD: Duration = Duration::from_secs(3);
/// 96 needles and 8 full rows are about 4 KB.
const MAX_BYTES: u64 = 16 * 1024;
const MAX_FILES: usize = 32;

/// What to put into the file when too many instances are on for all of it. Kirin OS decides
/// when, and names the needles on screen and the instances shown in full.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
struct Focus {
    needles: Vec<Uuid>,
    full: Vec<Uuid>,
}

/// How much of a snapshot a reader needs.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Detail {
    Full,
    /// Name, state, levels and needle facts only: no curves, no points, no reference rows.
    Slim,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub(crate) struct Want {
    /// The reader takes needles from the bus file.
    bus: bool,
    /// The reader takes needles from the older file of each instance.
    files: bool,
    /// The reader takes snapshots from the bus file.
    meter: bool,
    /// Absent: everything of every instance.
    focus: Option<Focus>,
}

impl Want {
    /// Any instance's needle belongs into the bus file.
    pub(super) fn needles(&self) -> bool {
        self.bus
    }

    pub(super) fn snapshots(&self) -> bool {
        self.meter
    }

    pub(super) fn needle(&self, owner: &Uuid) -> bool {
        self.bus
            && self
                .focus
                .as_ref()
                .is_none_or(|f| f.needles.contains(owner))
    }

    pub(super) fn needle_file(&self) -> bool {
        self.files
    }

    /// Somebody shows Hypha now, whichever way that reader takes the values.
    pub(super) fn anyone(&self) -> bool {
        self.bus || self.files || self.meter
    }

    pub(super) fn snapshot(&self, owner: &Uuid) -> Option<Detail> {
        self.meter.then(|| match &self.focus {
            Some(focus) if !focus.full.contains(owner) => Detail::Slim,
            _ => Detail::Full,
        })
    }

    /// Two readers: each gets all it asked for.
    fn join(self, other: Self) -> Self {
        let focus = match (self.anyone(), other.anyone()) {
            (false, _) => other.focus,
            (_, false) => self.focus,
            _ => self.focus.zip(other.focus).map(|(mut a, b)| {
                a.needles.extend(b.needles);
                a.full.extend(b.full);
                a
            }),
        };
        Self {
            bus: self.bus || other.bus,
            files: self.files || other.files,
            meter: self.meter || other.meter,
            focus,
        }
    }
}

#[derive(serde::Deserialize)]
struct Mark {
    v: u32,
    #[serde(default)]
    bus: bool,
    #[serde(default)]
    vu: bool,
    #[serde(default)]
    meter: bool,
    #[serde(default)]
    focus: Option<MarkFocus>,
}

#[derive(serde::Deserialize)]
struct MarkFocus {
    #[serde(default)]
    needles: Vec<String>,
    #[serde(default)]
    full: Vec<String>,
}

fn owners(names: &[String]) -> Vec<Uuid> {
    names
        .iter()
        .filter_map(|n| Uuid::parse_str(n).ok())
        .collect()
}

fn fresh(modified: SystemTime, now: SystemTime) -> bool {
    match now.duration_since(modified) {
        Ok(age) => age <= MAX_AGE,
        Err(ahead) => ahead.duration() <= MAX_AHEAD,
    }
}

fn read(path: &Path, now: SystemTime) -> Option<Want> {
    let meta = fs::symlink_metadata(path).ok()?;
    if !meta.is_file() || meta.len() > MAX_BYTES || !fresh(meta.modified().ok()?, now) {
        return None;
    }
    let mut text = Vec::new();
    fs::File::open(path)
        .ok()?
        .take(MAX_BYTES + 1)
        .read_to_end(&mut text)
        .ok()?;
    let mark: Mark = serde_json::from_slice(&text).ok()?;
    (mark.v == 1).then_some(Want {
        bus: mark.bus && mark.vu,
        files: mark.vu && !mark.bus,
        meter: mark.bus && mark.meter,
        focus: mark.focus.map(|focus| Focus {
            needles: owners(&focus.needles),
            full: owners(&focus.full),
        }),
    })
}

/// Everyone looking at `root` now. A missing folder, a link or an unreadable mark is nobody.
pub(super) fn look(root: &Path, now: SystemTime) -> Want {
    let Ok(entries) = fs::read_dir(root.join(DIRECTORY)) else {
        return Want::default();
    };
    entries
        .flatten()
        .take(MAX_FILES)
        .filter(|entry| entry.path().extension().is_some_and(|e| e == "json"))
        .filter_map(|entry| read(&entry.path(), now))
        .fold(Want::default(), Want::join)
}

#[cfg(test)]
mod tests {
    use super::*;

    const ALL: &str = r#"{"v":1,"bus":true,"vu":true,"meter":true}"#;

    fn folder(root: &Path) -> std::path::PathBuf {
        let folder = root.join(DIRECTORY);
        fs::create_dir(&folder).unwrap();
        folder
    }

    #[test]
    fn only_a_fresh_valid_mark_counts() {
        let root = tempfile::tempdir().unwrap();
        let now = SystemTime::now();
        assert_eq!(look(root.path(), now), Want::default());
        let mark = folder(root.path()).join("41.json");
        fs::write(&mark, ALL).unwrap();
        let want = look(root.path(), SystemTime::now());
        let anybody = Uuid::new_v4();
        assert!(want.needle(&anybody) && !want.needle_file());
        assert_eq!(want.snapshot(&anybody), Some(Detail::Full));
        assert!(!look(root.path(), now + Duration::from_secs(9)).anyone());
        for refused in ["", "{", r#"{"v":2,"bus":true,"vu":true}"#, "[1]"] {
            fs::write(&mark, refused).unwrap();
            assert!(!look(root.path(), SystemTime::now()).anyone(), "{refused}");
        }
        fs::write(&mark, r#"{"v":1,"vu":true}"#).unwrap();
        let older = look(root.path(), SystemTime::now());
        assert!(older.needle_file() && !older.needles() && !older.snapshots());
    }

    #[test]
    fn a_focus_narrows_only_when_every_reader_has_one() {
        let root = tempfile::tempdir().unwrap();
        let folder = folder(root.path());
        let [shown, full, rest] = [Uuid::new_v4(), Uuid::new_v4(), Uuid::new_v4()];
        let focus = format!(
            r#"{{"v":1,"bus":true,"vu":true,"meter":true,"focus":{{"needles":["{shown}"],"full":["{full}"]}}}}"#
        );
        fs::write(folder.join("41.json"), focus).unwrap();
        let want = look(root.path(), SystemTime::now());
        assert!(want.needle(&shown) && !want.needle(&full) && !want.needle(&rest));
        assert_eq!(want.snapshot(&full), Some(Detail::Full));
        assert_eq!(want.snapshot(&shown), Some(Detail::Slim));

        let other = format!(
            r#"{{"v":1,"bus":true,"vu":true,"meter":true,"focus":{{"needles":["{rest}"]}}}}"#
        );
        fs::write(folder.join("42.json"), other).unwrap();
        let both = look(root.path(), SystemTime::now());
        assert!(both.needle(&shown) && both.needle(&rest) && !both.needle(&full));

        fs::write(folder.join("42.json"), ALL).unwrap();
        let everything = look(root.path(), SystemTime::now());
        assert!(everything.needle(&full));
        assert_eq!(everything.snapshot(&rest), Some(Detail::Full));
    }
}

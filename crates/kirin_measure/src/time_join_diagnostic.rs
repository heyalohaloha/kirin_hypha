//! Opt-in LEVEL/TIME/SOUND diagnostics on the existing POST history IO worker.
//! The report has local playback ordinals and static reason codes only. Never put it in Work,
//! Record, the meter wire, or audio callbacks. READY describes the cache, not what a UI painted.
use std::{
    fs::{self, File, OpenOptions},
    io::Write,
    path::PathBuf,
    sync::{
        atomic::{AtomicU64, Ordering},
        Mutex, OnceLock,
    },
};

#[path = "time_join_clock_evidence.rs"]
mod clock_evidence;
pub(super) use clock_evidence::OriginFacts;

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub(super) enum Stage {
    #[default]
    ViewNoSelectedPre = 1,
    PostNotStarted = 2,
    PreMissing = 3,
    ClockOriginUnproved = 4,
    JoinWindowMissing = 5,
    ViewCacheReady = 6,
    PreIdentityChanged = 7,
    PublicationInvalid = 8,
    AuthorityChanged = 9,
    ApertureIncomplete = 10,
    ClockKindMismatch = 11,
    PlaybackPassMismatch = 12,
    RateLayoutMismatch = 13,
    AuxiliaryProofPending = 14,
    WorkerBusy = 15,
    PreNotStarted = 16,
    SoundCachePending = 17,
}

pub(super) type Run = (u64, u64, u64); // post token, local run, authority; never written to disk
const MAX_EVENTS: u16 = 512;

#[derive(Default)]
struct Ledger {
    run: Option<Run>,
    play: u64,
    seen: u32,
    before_run: u32,
    last_origin: Option<u16>,
    last_before_run_origin: Option<u16>,
    events: u16,
}

impl Ledger {
    #[cfg(test)]
    fn note(&mut self, run: Option<Run>, stage: Stage) -> Option<(u64, u8)> {
        self.note_origin(run, stage, OriginFacts::default())
    }
    fn note_origin(
        &mut self,
        run: Option<Run>,
        stage: Stage,
        origin: OriginFacts,
    ) -> Option<(u64, u8)> {
        if self.events >= MAX_EVENTS {
            return None;
        }
        if run.is_some() && run != self.run {
            self.run = run;
            self.play = self.play.saturating_add(1);
            self.seen = 0;
            self.before_run = 0;
            self.last_origin = None;
            self.last_before_run_origin = None;
        }
        if stage == Stage::ClockOriginUnproved {
            let previous = if run.is_some() {
                &mut self.last_origin
            } else {
                &mut self.last_before_run_origin
            };
            if *previous == Some(origin.0) {
                return None;
            }
            *previous = Some(origin.0);
        }
        let change_is_origin = stage == Stage::ClockOriginUnproved;
        let stage = stage as u8;
        let bit = 1_u32 << stage;
        let seen = if run.is_some() {
            &mut self.seen
        } else {
            &mut self.before_run
        };
        if !change_is_origin && *seen & bit != 0 {
            return None;
        }
        *seen |= bit;
        self.events += 1;
        Some((if run.is_some() { self.play } else { 0 }, stage))
    }
}

#[derive(Default)]
pub(super) struct Trace {
    ledger: Ledger,
    file: Option<File>,
    disabled: bool,
}

static DIRECTORY: OnceLock<Option<PathBuf>> = OnceLock::new();
static FILE_SERIAL: AtomicU64 = AtomicU64::new(1);

// The opt-in path is the dedicated leaf itself, never an arbitrary folder
// used by the ordinary audio/Record workflow. Also check the resolved leaf.
fn diagnostic_leaf(raw: Option<PathBuf>) -> Option<PathBuf> {
    let raw = raw?;
    let expected = std::ffi::OsStr::new("hypha-time-join");
    if !raw.is_absolute() || raw.file_name() != Some(expected) {
        return None;
    }
    let leaf = fs::canonicalize(raw).ok()?;
    (leaf.is_dir() && leaf.file_name() == Some(expected)).then_some(leaf)
}

fn directory() -> Option<&'static PathBuf> {
    DIRECTORY
        .get_or_init(|| {
            diagnostic_leaf(std::env::var_os("KIRIN_HYPHA_TIME_JOIN_DIAG_DIR").map(PathBuf::from))
        })
        .as_ref()
}

pub(super) struct Attempt<'a> {
    trace: &'a Mutex<Trace>,
    directory: &'static PathBuf,
    pub run: Option<Run>,
    pub stage: Stage,
    pub(super) origin_facts: OriginFacts,
}
impl<'a> Attempt<'a> {
    pub(super) fn begin(trace: &'a Mutex<Trace>) -> Option<Self> {
        Some(Self {
            trace,
            directory: directory()?,
            run: None,
            stage: Stage::ViewNoSelectedPre,
            origin_facts: OriginFacts::default(),
        })
    }
}
impl Drop for Attempt<'_> {
    fn drop(&mut self) {
        // The caller declares this guard before taking publication locks. Reverse drop order
        // puts the optional, bounded IO after those locks, even on early return.
        let Ok(mut target) = self.trace.try_lock() else {
            return;
        };
        if target.disabled {
            return;
        }
        let Some((play, stage)) =
            target
                .ledger
                .note_origin(self.run, self.stage, self.origin_facts)
        else {
            return;
        };
        if target.file.is_none() {
            let id = FILE_SERIAL.fetch_add(1, Ordering::Relaxed);
            let path = self
                .directory
                .join(format!("time-join-{}-{id}.tsv", std::process::id()));
            target.file = OpenOptions::new()
                .write(true)
                .create_new(true)
                .open(path)
                .ok();
        }
        let ok = target.file.as_mut().is_some_and(|file| {
            if self.stage == Stage::ClockOriginUnproved {
                writeln!(
                    file,
                    "{play}\t{stage}\torigin_facts=0x{:03x}",
                    self.origin_facts.0
                )
                .is_ok()
            } else {
                writeln!(file, "{play}\t{stage}").is_ok()
            }
        });
        if !ok {
            target.disabled = true; // no overwrite or endless retry after a failed diagnostic path
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn time_join_stages_have_stable_numbers_and_dedupe_by_playback() {
        let mut ledger = Ledger::default();
        let a = Some((701, 7, 909));
        let b = Some((701, 8, 909));
        assert_eq!(ledger.note(None, Stage::ViewNoSelectedPre), Some((0, 1)));
        assert_eq!(ledger.note(None, Stage::ViewNoSelectedPre), None);
        let ordered = [
            Stage::PostNotStarted,
            Stage::PreMissing,
            Stage::ClockOriginUnproved,
            Stage::JoinWindowMissing,
            Stage::ViewCacheReady,
            Stage::PreIdentityChanged,
            Stage::PublicationInvalid,
            Stage::AuthorityChanged,
            Stage::ApertureIncomplete,
            Stage::ClockKindMismatch,
            Stage::PlaybackPassMismatch,
            Stage::RateLayoutMismatch,
            Stage::AuxiliaryProofPending,
            Stage::WorkerBusy,
            Stage::PreNotStarted,
            Stage::SoundCachePending,
        ];
        for (i, stage) in ordered.into_iter().enumerate() {
            assert_eq!(ledger.note(a, stage), Some((1, i as u8 + 2)));
            assert_eq!(ledger.note(a, stage), None);
        }
        assert_eq!(ledger.note(b, Stage::ClockOriginUnproved), Some((2, 4)));
        assert_eq!(
            ledger.note(Some((701, 8, 910)), Stage::ClockOriginUnproved),
            Some((3, 4))
        );
        assert_eq!(ledger.note(None, Stage::PreMissing), Some((0, 3)));
    }

    #[test]
    fn time_join_diagnostics_require_explicit_dedicated_absolute_leaf() {
        let root = std::env::temp_dir().join(format!("kirin-time-join-{}", std::process::id()));
        let leaf = root.join("hypha-time-join");
        assert!(diagnostic_leaf(None).is_none());
        assert!(diagnostic_leaf(Some(PathBuf::from("hypha-time-join"))).is_none());
        assert!(diagnostic_leaf(Some(leaf.clone())).is_none());
        fs::create_dir_all(&leaf).unwrap();
        assert!(diagnostic_leaf(Some(root.clone())).is_none());
        assert_eq!(
            diagnostic_leaf(Some(leaf.clone())),
            Some(fs::canonicalize(&leaf).unwrap())
        );
        std::fs::remove_dir(&leaf).unwrap();
        std::fs::remove_dir(&root).unwrap();
    }

    #[test]
    fn clock_origin_changes_are_not_suppressed_by_the_first_stage4_record() {
        let mut ledger = Ledger::default();
        let stage = Stage::ClockOriginUnproved;
        let run = Some((701, 7, 909));
        let other = Some((701, 8, 909));
        assert_eq!(
            ledger.note_origin(None, stage, OriginFacts(0)),
            Some((0, 4))
        );
        assert_eq!(ledger.note_origin(None, stage, OriginFacts(0)), None);
        assert_eq!(ledger.note_origin(run, stage, OriginFacts(0)), Some((1, 4)));
        assert_eq!(ledger.note_origin(run, stage, OriginFacts(1)), Some((1, 4)));
        assert_eq!(ledger.note_origin(run, stage, OriginFacts(1)), None);
        assert_eq!(ledger.note(run, Stage::ViewCacheReady), Some((1, 6)));
        assert_eq!(ledger.note_origin(run, stage, OriginFacts(1)), None);
        assert_eq!(ledger.note_origin(run, stage, OriginFacts(0)), Some((1, 4)));
        assert_eq!(
            ledger.note_origin(other, stage, OriginFacts(0)),
            Some((2, 4))
        );
        assert_eq!(
            ledger.note_origin(None, stage, OriginFacts(0)),
            Some((0, 4))
        );
    }

    #[test]
    fn same_play_stage4_changes_reach_the_actual_file_without_identities() {
        let root = std::env::temp_dir().join(format!("kirin-stage4-test-{}", std::process::id()));
        fs::create_dir(&root).unwrap();
        let path = root.join("hypha-time-join");
        fs::create_dir(&path).unwrap();
        let directory: &'static PathBuf = Box::leak(Box::new(path.clone()));
        let trace = Mutex::new(Trace::default());
        for facts in [0, 0, 0x3ef, 0x3ef, 3] {
            drop(Attempt {
                trace: &trace,
                directory,
                run: Some((701, 7, 909)),
                stage: Stage::ClockOriginUnproved,
                origin_facts: OriginFacts(facts),
            });
        }
        let files = fs::read_dir(&path)
            .unwrap()
            .collect::<std::io::Result<Vec<_>>>()
            .unwrap();
        assert_eq!(files.len(), 1);
        let receipt = fs::read_to_string(files[0].path()).unwrap();
        assert_eq!(
            receipt,
            "1\t4\torigin_facts=0x000\n1\t4\torigin_facts=0x3ef\n1\t4\torigin_facts=0x003\n"
        );
        drop(trace);
        fs::remove_dir_all(root).unwrap();
    }

    #[test]
    fn no_trace_directory_means_no_evidence_and_stage4_changes_still_hit_cap() {
        let mut ledger = Ledger::default();
        let run = Some((701, 7, 909));
        let stage = Stage::ClockOriginUnproved;
        assert!(diagnostic_leaf(None).is_none());
        assert!(diagnostic_leaf(Some(PathBuf::from("hypha-time-join"))).is_none());
        for i in 0..MAX_EVENTS {
            assert_eq!(
                ledger.note_origin(run, stage, OriginFacts(i % 2)),
                Some((1, 4))
            );
        }
        assert_eq!(ledger.note_origin(run, stage, OriginFacts(2)), None);
        assert_eq!(ledger.note(Some((701, 8, 909)), Stage::PreMissing), None);
    }

    #[test]
    fn time_join_trace_is_bounded() {
        let mut ledger = Ledger::default();
        for count in 0..u64::from(MAX_EVENTS) {
            assert_eq!(
                ledger.note(Some((10, count, 11)), Stage::ViewCacheReady),
                Some((count + 1, 6))
            );
        }
        assert_eq!(
            ledger.note(Some((11, 12, 13)), Stage::PublicationInvalid),
            None
        );
    }
}

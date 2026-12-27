//! 定期の見回りが読む合図の file を、module に 1 つの見張りで分け合う。
//! 無い file は、入れ物の folder の更新時刻が替わらない間は開かない。ある file は（更新時刻・大きさ・file の番号）
//! が替わった時だけ中を読む。合図はどれも「別の名で書いて置き換える」ので、現れた・消えた・替わったは folder の
//! 更新時刻に出る。取りこぼしに備えて、無い file も [`RECHECK`] ごとには直に確かめる。
//! 書き替えの判断に使う読み（読んで書き戻す道）には使わない。見回りだけが使う。

use std::collections::HashMap;
use std::fs;
use std::io::ErrorKind;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, OnceLock, PoisonError};
use std::time::{Duration, Instant, SystemTime};

/// 同じ答えをそのまま使う長さ。見回りの周期（100 ms）に足される遅れの上限でもある。
const SHARE: Duration = Duration::from_millis(30);
/// 無い file を直に確かめ直す間隔。
const RECHECK: Duration = Duration::from_secs(2);
/// folder の更新時刻がこれより新しい間は信じない（時刻の刻みの内側の書き足しを落とさない）。
const SETTLE: Duration = Duration::from_millis(200);
const LIMIT: usize = 4096;

#[derive(Clone, Copy, PartialEq, Eq)]
struct Stamp {
    modified: Option<SystemTime>,
    len: u64,
    number: u64,
}

fn stamp(meta: &fs::Metadata) -> Stamp {
    #[cfg(unix)]
    let number = std::os::unix::fs::MetadataExt::ino(meta);
    #[cfg(not(unix))]
    let number = 0;
    Stamp {
        modified: meta.modified().ok(),
        len: meta.len(),
        number,
    }
}

struct Seen {
    at: Instant,
    folder: Option<SystemTime>,
    file: Option<(Stamp, Arc<[u8]>)>,
}

pub(crate) struct Gate {
    share: Duration,
    recheck: Duration,
    settle: Duration,
    folders: HashMap<PathBuf, (Instant, Option<SystemTime>)>,
    files: HashMap<PathBuf, Seen>,
    /// file system に触れた回数（試験が数える）。
    pub(crate) touches: u64,
}

impl Gate {
    pub(crate) fn new(share: Duration, recheck: Duration, settle: Duration) -> Self {
        Self {
            share,
            recheck,
            settle,
            folders: HashMap::new(),
            files: HashMap::new(),
            touches: 0,
        }
    }

    fn folder(&mut self, folder: &Path, now: Instant) -> Option<SystemTime> {
        if let Some((at, modified)) = self.folders.get(folder) {
            if now.saturating_duration_since(*at) < self.share {
                return *modified;
            }
        }
        self.touches += 1;
        let modified = fs::metadata(folder)
            .ok()
            .and_then(|meta| meta.modified().ok());
        self.folders.insert(folder.to_path_buf(), (now, modified));
        modified
    }

    pub(crate) fn read(
        &mut self,
        path: &Path,
        now: Instant,
        wall: SystemTime,
    ) -> Option<Arc<[u8]>> {
        if self.files.len() >= LIMIT || self.folders.len() >= LIMIT {
            self.files.clear();
            self.folders.clear();
        }
        let folder = self.folder(path.parent()?, now)?;
        let settled = wall
            .duration_since(folder)
            .is_ok_and(|age| age >= self.settle);
        if let Some(seen) = self.files.get(path) {
            let age = now.saturating_duration_since(seen.at);
            if seen.folder == Some(folder) {
                match &seen.file {
                    None if settled && age < self.recheck => return None,
                    Some((_, bytes)) if age < self.share => return Some(bytes.clone()),
                    _ => {}
                }
            }
        }
        self.touches += 1;
        // 「無い」と覚えるのは本当に無い時だけ。在るのに読めなかった 1 回（書き替えとの重なり・検査の app）は
        // 覚えず、次の見回りで読み直す。
        let file = match fs::metadata(path) {
            Ok(meta) => {
                let stamp = stamp(&meta);
                let kept = self
                    .files
                    .get(path)
                    .and_then(|seen| seen.file.as_ref())
                    .filter(|(old, _)| *old == stamp && settled)
                    .map(|(_, bytes)| bytes.clone());
                let bytes = kept.or_else(|| {
                    self.touches += 1;
                    fs::read(path).ok().map(Arc::from)
                });
                let Some(bytes) = bytes else {
                    self.files.remove(path);
                    return None;
                };
                Some((stamp, bytes))
            }
            Err(error) if error.kind() == ErrorKind::NotFound => None,
            Err(_) => {
                self.files.remove(path);
                return None;
            }
        };
        let bytes = file.as_ref().map(|(_, bytes)| bytes.clone());
        let seen = Seen {
            at: now,
            folder: Some(folder),
            file,
        };
        self.files.insert(path.to_path_buf(), seen);
        bytes
    }
}

/// この module の見回りが分け合う読み。
pub(crate) fn read(path: &Path) -> Option<Arc<[u8]>> {
    // 試験は書いた直後の読みを続けて確かめるので、分け合わない。分け合う形は下の試験が直に見る。
    if cfg!(test) {
        return fs::read(path).ok().map(Arc::from);
    }
    static GATE: OnceLock<Mutex<Gate>> = OnceLock::new();
    GATE.get_or_init(|| Mutex::new(Gate::new(SHARE, RECHECK, SETTLE)))
        .lock()
        .unwrap_or_else(PoisonError::into_inner)
        .read(path, Instant::now(), SystemTime::now())
}

/// 見回りで読む Record の合図（正本）。
pub(crate) fn read_signal(
    base_dir: &Path,
    project_hash: &str,
    post_instance_id: &str,
) -> Option<crate::record_signal::RecordSignal> {
    let path = crate::record_signal::signal_path(base_dir, project_hash, post_instance_id);
    serde_json::from_slice(&read(&path)?).ok()
}

/// 見回りで読む、この PRE の受け箱。合図を消す・partner を戻す判断は record_signal の直の読みで行う。
pub(crate) fn read_target_signal(
    base_dir: &Path,
    pre_instance_id: &str,
) -> Option<crate::record_signal::TargetedSignal> {
    let path = crate::record_signal::target_signal_path(base_dir, pre_instance_id);
    crate::record_signal::parse_target_signal(&read(&path)?, pre_instance_id)
}

#[cfg(test)]
#[path = "poll_gate_tests.rs"]
mod tests;

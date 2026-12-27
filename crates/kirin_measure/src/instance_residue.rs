//! 一時の置き場 `<tmp>/kirin/{組}/{個体}/` に利用者の機械で残り続けないための後片付け。
//!
//! 2 つの道だけを持つ。どちらも音の thread からは呼ばない。
//! - [`close_instance_dir`]: 個体が普通に閉じる時。watch の印を外した後に、その印を名乗る
//!   snapshot と、他に持ち主の居ない付き物だけを消す。
//! - [`sweep_orphans`]: 起動の後の IO thread で 1 回。持ち主の process がもう居ない、24 時間より
//!   古い個体の folder だけを、1 回に [`SWEEP_LIMIT`] 個まで消す。
//!
//! 守ること:
//! - 組と個体の名前が UUID、置き場の名前が `kirin` の folder にしか触らない。
//! - symlink・知らない名前・読めない物が 1 つでもある個体の folder は、丸ごと残す。
//! - 再帰削除はしない。調べた file を 1 つずつ消し、folder は空の時だけ消す。同じ個体が途中で
//!   起きても、その新しい file が残り、folder も残る（消えた snapshot は次の周期で書き直される）。

use std::fs::{self, OpenOptions};
use std::io::{self, Read};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant, SystemTime};

use uuid::Uuid;

use crate::meter_session::space_tap;

#[path = "instance_residue_process.rs"]
mod process;
pub(crate) use process::{process_state, ProcessState};

const ROOT_NAME: &str = "kirin";
const WATCH_DIR: &str = ".watch_owners";
const PAIR_DIR: &str = ".pair_owners";
const SNAPSHOTS: [&str; 2] = ["pre.json", "post.json"];
pub(crate) const ORPHAN_AGE: Duration = Duration::from_secs(24 * 60 * 60);
pub(crate) const SWEEP_LIMIT: usize = 50;
const SWEEP_DELAY: Duration = Duration::from_secs(5);
const MAX_SNAPSHOT_BYTES: u64 = 64 * 1024;

#[derive(Debug, Clone, PartialEq, Eq)]
struct Entry {
    /// 個体の folder からの相対の名前。
    parts: Vec<String>,
    is_dir: bool,
    len: u64,
    modified: SystemTime,
}

impl Entry {
    fn path(&self, dir: &Path) -> PathBuf {
        self.parts
            .iter()
            .fold(dir.to_path_buf(), |path, p| path.join(p))
    }

    fn is_file_in(&self, parent: &str) -> bool {
        !self.is_dir && self.parts.len() == 2 && self.parts[0] == parent
    }

    fn is_lease(&self) -> bool {
        (self.is_file_in(WATCH_DIR) || self.is_file_in(PAIR_DIR))
            && self.parts[1].ends_with(".lease")
    }

    fn is_snapshot(&self) -> bool {
        !self.is_dir && self.parts.len() == 1 && SNAPSHOTS.contains(&self.parts[0].as_str())
    }
}

fn is_uuid(name: &str) -> bool {
    Uuid::parse_str(name).is_ok_and(|id| id.hyphenated().to_string() == name)
}

fn is_real_dir(path: &Path) -> bool {
    fs::symlink_metadata(path).is_ok_and(|meta| meta.is_dir())
}

/// Hypha の置き場の個体の folder なら、置き場の root を返す。
fn guarded_root(instance_dir: &Path) -> Option<&Path> {
    let project = instance_dir.parent()?;
    let root = project.parent()?;
    let named = |path: &Path| path.file_name().and_then(|n| n.to_str()).map(str::to_owned);
    (is_uuid(&named(instance_dir)?)
        && is_uuid(&named(project)?)
        && named(root)? == ROOT_NAME
        && is_real_dir(root)
        && is_real_dir(project)
        && is_real_dir(instance_dir))
    .then_some(root)
}

/// atomic write の残り（`.{名}.tmp.{pid}.{n}` と古い `{名}.tmp`）なら、本体の名前と pid。
fn split_tmp(name: &str) -> (&str, Option<u32>) {
    if let Some((base, tail)) = name.strip_prefix('.').and_then(|n| n.rsplit_once(".tmp.")) {
        if let Some((pid, n)) = tail.split_once('.') {
            if let (Ok(pid), Ok(_)) = (pid.parse::<u32>(), n.parse::<u64>()) {
                return (base, Some(pid));
            }
        }
    }
    (name.strip_suffix(".tmp").unwrap_or(name), None)
}

fn known_name(parts: &[&str], is_dir: bool, instance: &str) -> bool {
    let id = |s: &str| crate::path_identity::is_path_safe_component(s);
    let base = |s| split_tmp(s).0;
    match (parts, is_dir) {
        ([d], true) => [WATCH_DIR, PAIR_DIR, "spectrum", "attack", "local_blind"].contains(d),
        ([n], false) => {
            let n = base(n);
            SNAPSHOTS.contains(&n)
                || n == crate::meter_delta_history::METER_HISTORY_EXCHANGE_FILE
                || n == "w5_level_history.json"
                || n == format!("link_request.{instance}.json")
        }
        ([WATCH_DIR, n], false) => [
            ".lease",
            ".vu.json",
            ".vu2.json",
            ".freq.json",
            space_tap::FILE_SUFFIX,
            space_tap::ASK_SUFFIX,
        ]
        .iter()
        .any(|suffix| base(n).strip_suffix(suffix).is_some_and(is_uuid)),
        ([PAIR_DIR, n], false) => n.strip_suffix(".lease").is_some_and(|stem| {
            stem.len() == 69
                && stem.get(..36).is_some_and(is_uuid)
                && stem.get(36..37) == Some("-")
                && stem[37..].bytes().all(|b| b.is_ascii_hexdigit())
        }),
        (["spectrum", n], false) => [
            "request.json",
            "ready.json",
            "pre.bin",
            "pre_perceptual.bin",
        ]
        .contains(&base(n)),
        (["attack", n], false) => base(n) == "pre.bin",
        (["local_blind", n], false) => ["request.json", "armed.json"].contains(&base(n)),
        (["local_blind", d], true) => ["completed", "consumed", "failed"].contains(d),
        (["local_blind", "completed", n], false) => base(n).strip_suffix(".pcm").is_some_and(id),
        (["local_blind", "consumed" | "failed", n], false) => {
            base(n).strip_suffix(".json").is_some_and(id)
        }
        _ => false,
    }
}

/// 個体の folder の中身。知らない名前・symlink・読めない物があれば `None`（触らない）。
fn inventory(dir: &Path) -> Option<Vec<Entry>> {
    let instance = dir.file_name()?.to_str()?;
    let mut out = Vec::new();
    let mut pending: Vec<Vec<String>> = vec![Vec::new()];
    while let Some(parent) = pending.pop() {
        let path = parent
            .iter()
            .fold(dir.to_path_buf(), |path, p| path.join(p));
        for child in fs::read_dir(path).ok()? {
            let child = child.ok()?;
            let mut parts = parent.clone();
            parts.push(child.file_name().to_str()?.to_owned());
            let meta = fs::symlink_metadata(child.path()).ok()?;
            let names: Vec<&str> = parts.iter().map(String::as_str).collect();
            if !(meta.is_dir() || meta.is_file()) || !known_name(&names, meta.is_dir(), instance) {
                return None;
            }
            if meta.is_dir() {
                pending.push(parts.clone());
            }
            out.push(Entry {
                parts,
                is_dir: meta.is_dir(),
                len: meta.len(),
                modified: meta.modified().ok()?,
            });
        }
    }
    out.sort_by(|a, b| a.parts.cmp(&b.parts));
    Some(out)
}

/// lock を取れた時だけ「持ち主は居ない」。調べられない時は居る側に数える。
fn lease_is_held(path: &Path) -> bool {
    match OpenOptions::new().read(true).write(true).open(path) {
        Ok(file) => match file.try_lock() {
            Ok(()) => {
                let _ = file.unlock();
                false
            }
            Err(_) => true,
        },
        Err(error) => error.kind() != io::ErrorKind::NotFound,
    }
}

fn read_snapshot(path: &Path) -> Option<serde_json::Value> {
    let mut bytes = Vec::new();
    fs::File::open(path)
        .ok()?
        .take(MAX_SNAPSHOT_BYTES + 1)
        .read_to_end(&mut bytes)
        .ok()?;
    if bytes.len() as u64 > MAX_SNAPSHOT_BYTES {
        return None;
    }
    serde_json::from_slice(&bytes).ok()
}

fn remove_file(path: &Path) -> bool {
    match fs::remove_file(path) {
        Ok(()) => true,
        Err(error) => error.kind() == io::ErrorKind::NotFound,
    }
}

/// 空の folder だけを、深い方から個体、組の順に消す。個体の folder が無くなれば `true`。
fn remove_empty(dir: &Path, entries: &[Entry]) -> bool {
    let mut dirs: Vec<&Entry> = entries.iter().filter(|e| e.is_dir).collect();
    dirs.sort_by_key(|e| std::cmp::Reverse(e.parts.len()));
    for entry in dirs {
        let _ = fs::remove_dir(entry.path(dir));
    }
    let removed = fs::remove_dir(dir).is_ok();
    if removed {
        if let Some(project) = dir.parent() {
            let _ = fs::remove_dir(project);
        }
    }
    removed
}

/// 個体が普通に閉じる時の後片付け。`owner_id` の watch の印は呼ぶ前に外しておく。
pub(crate) fn close_instance_dir(instance_dir: &Path, owner_id: &str) {
    // panic で降りる時は watchdog が同じ個体を作り直すので、何も消さない。
    if std::thread::panicking() || guarded_root(instance_dir).is_none() {
        return;
    }
    let Some(entries) = inventory(instance_dir) else {
        return;
    };
    // 同じ個体 ID で別の実行体が起きていれば、自分の sidecar だけを消す。
    let shared = entries
        .iter()
        .any(|e| e.is_file_in(WATCH_DIR) && e.is_lease() && lease_is_held(&e.path(instance_dir)));
    let own_prefix = format!("{owner_id}.");
    for entry in entries.iter().filter(|e| e.is_file_in(WATCH_DIR)) {
        if split_tmp(&entry.parts[1]).0.starts_with(&own_prefix) {
            remove_file(&entry.path(instance_dir));
        }
    }
    if shared {
        return;
    }
    let mut foreign = false;
    for entry in entries.iter().filter(|e| e.is_snapshot()) {
        let path = entry.path(instance_dir);
        let ours =
            read_snapshot(&path).is_some_and(|v| v["watch_owner_id"].as_str() == Some(owner_id));
        if ours {
            foreign |= !remove_file(&path);
        } else {
            foreign |= path.exists();
        }
    }
    if !foreign {
        for entry in entries.iter().filter(|e| !e.is_dir && !e.is_snapshot()) {
            let path = entry.path(instance_dir);
            // pair の印は engine が持つ。engine が外す（`prune_released_instance_dir`）。
            if entry.is_file_in(PAIR_DIR) || (entry.is_lease() && lease_is_held(&path)) {
                continue;
            }
            let other_process = entry
                .parts
                .last()
                .and_then(|n| split_tmp(n).1)
                .is_some_and(|pid| pid != std::process::id());
            if !other_process {
                remove_file(&path);
            }
        }
    }
    remove_empty(instance_dir, &entries);
}

/// engine が pair の印を外した後の片付け。`owner_id` の外れた pair の印を消し、空なら folder も消す。
/// Unix は印を外す時に消えている。Windows は外した印の file が残るので、ここで消す。
pub(crate) fn prune_released_instance_dir(instance_dir: &Path, owner_id: &str) {
    if guarded_root(instance_dir).is_none() {
        return;
    }
    let Some(mut entries) = inventory(instance_dir) else {
        return;
    };
    let own_prefix = format!("{owner_id}-");
    entries.retain(|e| {
        let own = e.is_file_in(PAIR_DIR) && e.parts[1].starts_with(&own_prefix);
        let path = e.path(instance_dir);
        !(own && !lease_is_held(&path) && remove_file(&path))
    });
    if entries.iter().all(|e| e.is_dir) {
        remove_empty(instance_dir, &entries);
    }
}

/// 持ち主の process がもう居ないと言い切れる時だけ `true`。
fn owner_is_gone(dir: &Path, entries: &[Entry], probe: &dyn Fn(u32) -> ProcessState) -> bool {
    let Some(newest) = entries.iter().map(|e| e.modified).max() else {
        // 中身の無い folder は、書いている実行体が居ない（居れば watch の印がある）。
        return true;
    };
    let mut pids = Vec::new();
    let mut had_lease = false;
    for entry in entries.iter().filter(|e| !e.is_dir) {
        let path = entry.path(dir);
        if entry.is_lease() {
            had_lease = true;
            if lease_is_held(&path) {
                return false;
            }
        }
        if let Some(pid) = entry.parts.last().and_then(|n| split_tmp(n).1) {
            pids.push(pid);
        }
        if entry.is_snapshot() {
            let Some(snapshot) = read_snapshot(&path) else {
                return false;
            };
            if let Some(pid) = snapshot["host_process_id"].as_u64() {
                let Ok(pid) = u32::try_from(pid) else {
                    return false;
                };
                pids.push(pid);
            }
        }
    }
    let gone = |pid: &u32| match probe(*pid) {
        ProcessState::Gone => true,
        // 最後の更新より後に起きた process は、同じ番号を使い回した別の物。
        ProcessState::Alive(Some(started)) => started > newest + Duration::from_secs(2),
        ProcessState::Alive(None) => false,
    };
    let has_files = entries.iter().any(|e| !e.is_dir);
    pids.iter().all(gone) && (!pids.is_empty() || had_lease || !has_files)
}

fn is_old(modified: SystemTime, now: SystemTime) -> bool {
    now.duration_since(modified)
        .is_ok_and(|age| age >= ORPHAN_AGE)
}

fn remove_orphan(
    dir: &Path,
    now: SystemTime,
    probe: &dyn Fn(u32) -> ProcessState,
    before_remove: &dyn Fn(&Path),
) -> bool {
    let Ok(own) = fs::symlink_metadata(dir).and_then(|m| m.modified()) else {
        return false;
    };
    let Some(entries) = inventory(dir) else {
        return false;
    };
    let newest = entries.iter().map(|e| e.modified).fold(own, Ord::max);
    if !is_old(newest, now) || !owner_is_gone(dir, &entries, probe) {
        return false;
    }
    before_remove(dir);
    // 調べた後に起きた個体（新しい印・書き直し）があれば、何も消さない。
    if inventory(dir).as_ref() != Some(&entries) || !owner_is_gone(dir, &entries, probe) {
        return false;
    }
    // OS が読む snapshot を先に、印を最後に消す。
    let mut files: Vec<&Entry> = entries.iter().filter(|e| !e.is_dir).collect();
    files.sort_by_key(|e| (e.is_lease(), !e.is_snapshot()));
    for entry in files {
        let path = entry.path(dir);
        if (entry.is_lease() && lease_is_held(&path)) || !remove_file(&path) {
            return false;
        }
    }
    remove_empty(dir, &entries)
}

fn uuid_dirs(parent: &Path) -> Vec<PathBuf> {
    let Ok(entries) = fs::read_dir(parent) else {
        return Vec::new();
    };
    entries
        .flatten()
        .filter(|e| e.file_type().is_ok_and(|kind| kind.is_dir()))
        .filter(|e| e.file_name().to_str().is_some_and(is_uuid))
        .map(|e| e.path())
        .collect()
}

/// 置き場の残りを消す。消した個体の folder の数を返す（最大 [`SWEEP_LIMIT`]）。
pub(crate) fn sweep_orphans(
    root: &Path,
    now: SystemTime,
    probe: &dyn Fn(u32) -> ProcessState,
    before_remove: &dyn Fn(&Path),
) -> usize {
    if root.file_name().and_then(|n| n.to_str()) != Some(ROOT_NAME) || !is_real_dir(root) {
        return 0;
    }
    let mut removed = 0;
    for project in uuid_dirs(root) {
        let old_project = fs::symlink_metadata(&project)
            .and_then(|m| m.modified())
            .is_ok_and(|modified| is_old(modified, now));
        for instance in uuid_dirs(&project) {
            if removed >= SWEEP_LIMIT {
                return removed;
            }
            removed += usize::from(remove_orphan(&instance, now, probe, before_remove));
        }
        if old_project {
            let _ = fs::remove_dir(&project);
        }
    }
    removed
}

/// IO thread の周期から呼ぶ。起動の少し後に、この binary で 1 回だけ掃く。
pub(crate) fn service_startup_sweep(first_seen: &mut Option<Instant>, instance_dir: &Path) {
    static DONE: AtomicBool = AtomicBool::new(false);
    service_sweep_once(&DONE, first_seen, instance_dir, Instant::now());
}

fn service_sweep_once(
    done: &AtomicBool,
    first_seen: &mut Option<Instant>,
    instance_dir: &Path,
    now: Instant,
) -> usize {
    if done.load(Ordering::Relaxed) {
        return 0;
    }
    let first = *first_seen.get_or_insert(now);
    if now.duration_since(first) < SWEEP_DELAY {
        return 0;
    }
    let Some(root) = guarded_root(instance_dir) else {
        return 0;
    };
    if done.swap(true, Ordering::Relaxed) {
        return 0;
    }
    // The same one-time non-audio startup service can reclaim only known legacy
    // Windows Record spool files. Tests never scan the actual system temp root.
    #[cfg(all(windows, not(any(test, feature = "test-support"))))]
    {
        let spools = crate::record_spool::sweep_managed_legacy();
        if spools > 0 {
            log::info!("[residue] removed {spools} unused legacy Record spools");
        }
    }
    let removed = sweep_orphans(root, SystemTime::now(), &process_state, &|_| {});
    if removed > 0 {
        log::info!("[residue] removed {removed} orphaned watch folders");
    }
    removed
}

#[cfg(test)]
#[path = "instance_residue_tests.rs"]
mod tests;

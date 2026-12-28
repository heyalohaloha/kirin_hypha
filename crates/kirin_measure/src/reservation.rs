//! B-127 (G-115-364/365/366): per-PRE reservation — cross-process safe atomic claim。
//!
//! 記録 cap は **distinct pairing** 単位（[`crate::exclusion`]）。active marker が io_thread に
//! よって書かれるのは 収録の確定の **後** であり、その間（収録開始→writer_start）に複数の収録 が
//! 同じ count を読んで cap を超過する TOCTOU 窓があった（B-127 1309b9d が自認）。reservation は
//! 収録の確定時に同期的に枠ファイルを **atomic claim**（tempfile + `hard_link` の EEXIST 排他 /
//! G-115-366 (A)）し、その窓を cross-process（同一 `~/Library/Application Support/Kirin OS/
//! plugin_data/` を共有する別 DAW/別プロセス含む）で閉じる。final 枠は link するまで dir entry を
//! 持たないため、reserve 進行中に sweep/count が「0-byte/incomplete な final」を観測する窓が無い。
//!
//! - 枠ファイル: `{plugin_data}/{project_hash}/record_reservation/{pre_instance_id}.json`
//! - 1 PRE = 1 枠。payload の `post_instance_id` が現在の唯一の owner。
//!   異なる POST は同じ PRE を同時に予約できないため、PRE の単一 Record inbox と契約が一致する。
//! - cap count（[`count_frames`]）は **`record_reservation/*.json` の物理存在数のみ**で数える。
//!   marker JSON は参照しない（第二の独立 count を持たない）/ parse もしない（壊れ枠も存在側で
//!   数える＝under-count しない）/ TTL を count から引かない（古い枠も存在すれば数える）。
//! - POST IO thread は所有する1ファイルの mtime lease だけを更新する。孤児回収はプラグイン起動時の
//!   全履歴 sweep ではなく、利用者の Record 操作時に現在 project の予約棚（上限12件）だけを確認する。
//! - 解放: POST stop（[`crate::record_signal`] 経路）で明示削除 + 孤児は grace-based sweep。

use chrono::{DateTime, Utc};
use serde::{Deserialize, Serialize};
use std::fs::{self, File, FileTimes, OpenOptions};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::time::SystemTime;

use crate::plugin_data::{PluginDataFile, Role as PluginDataRole, Status};

/// `{project_hash}/` 直下の予約サブディレクトリ名（instance_id ではない / exclusion scan は skip）。
pub const RESERVATION_SUBDIR: &str = "record_reservation";

/// reservation が枠を保持できる最大秒数。active marker が現れる窓（収録開始→writer_start, 通常 1 tick
/// =100ms 程度）を十分覆う保守値。超過は孤児として count 除外 + sweep 対象。`STALE_SECONDS` と同値。
pub const RESERVATION_TTL_SECS: i64 = 60;

/// Active POST が exact reservation lease を更新する周期。TTL より十分短く、Record中でも
/// project/history scan は一切行わず1 inodeの mtime だけを更新する。
pub const RESERVATION_LEASE_REFRESH_SECS: u64 = 10;

const RESERVATION_LEASE_VERSION: u8 = 2;

/// PRE ownership claim の正規化キー。
fn pre_owner_key(pre_instance_id: &str) -> String {
    crate::path_identity::guard_path_component(pre_instance_id, "reservation.pre_owner_key")
        .into_owned()
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
struct ReservationFile {
    pre_instance_id: String,
    post_instance_id: String,
    /// rfc3339。TTL / sweep の age 判定に使う。
    reserved_at: String,
    /// v2+: mtime は active owner が更新する exact lease。欠落は旧版 reservation。
    #[serde(default)]
    lease_version: u8,
}

/// Cross-process serialization for one project's tiny reservation registry. The lock file is
/// stable; a process crash releases the OS lock automatically and leaves no stale lock state.
pub(crate) struct ProjectLock(File);

impl ProjectLock {
    pub(crate) fn acquire(dir: &Path) -> std::io::Result<Self> {
        crate::atomic_file::durable::create_dir_all(dir)?;
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .open(dir.join(".registry.lock"))?;
        file.lock()?;
        Ok(Self(file))
    }
}

impl Drop for ProjectLock {
    fn drop(&mut self) {
        let _ = self.0.unlock();
    }
}

/// [`reserve_pairing`] の結果。
#[derive(Debug, PartialEq, Eq)]
pub enum ReserveOutcome {
    /// 本呼び出しが枠を新規作成した（reject 時は呼び出し側が解放する責務を持つ）。
    Created,
    /// 既に同 pairing の reservation が存在した（EEXIST）。枠は既に確保済み。
    AlreadyReserved,
    /// 同じ PRE を別 POST が既に所有している。上書きせず利用者へ競合を返す。
    PreInUse,
    /// A Reference or local PRE/POST Blind audition owns the project admission lease.
    AuditionInUse,
}

pub(crate) fn reservation_dir(base_dir: &Path, project_hash: &str) -> PathBuf {
    // B-128 (G-115-370): within-base wall（project_hash 成分）。
    let ph =
        crate::path_identity::guard_path_component(project_hash, "reservation.dir.project_hash");
    base_dir.join(&*ph).join(RESERVATION_SUBDIR)
}

fn reservation_path(base_dir: &Path, project_hash: &str, pre_iid: &str) -> PathBuf {
    reservation_dir(base_dir, project_hash).join(format!("{}.json", pre_owner_key(pre_iid)))
}

/// pairing 枠を **atomic claim**（tempfile + `hard_link` / G-115-366 A）で予約する（cross-process safe）。
///
/// 既に同 pairing の枠があれば [`ReserveOutcome::AlreadyReserved`]（`hard_link` の EEXIST）。
/// 新規作成できれば [`ReserveOutcome::Created`]。final 枠は link した時点で必ず完全 JSON を指す
/// （temp に write_all + sync_all してから link するため・0-byte/incomplete な final は出現しない）。
pub fn reserve_pairing(
    base_dir: &Path,
    project_hash: &str,
    pre_iid: &str,
    post_iid: &str,
) -> std::io::Result<ReserveOutcome> {
    reserve_pairing_at(base_dir, project_hash, pre_iid, post_iid, Utc::now())
}

/// [`reserve_pairing`] の時刻注入版（テスト用）。`now` は reserved_at に焼く。
pub fn reserve_pairing_at(
    base_dir: &Path,
    project_hash: &str,
    pre_iid: &str,
    post_iid: &str,
    now: DateTime<Utc>,
) -> std::io::Result<ReserveOutcome> {
    let dir = reservation_dir(base_dir, project_hash);
    let _project_lock = ProjectLock::acquire(&dir)?;
    // Explicit Record is the only recovery boundary. The registry is capped at 12 live entries,
    // so this work is bounded by the product contract and never scales with stored history.
    reclaim_stale_project_reservations_unlocked(base_dir, project_hash, now);
    if crate::project_audition_lease::ProjectAuditionLease::active_while_registry_locked(&dir)? {
        return Ok(ReserveOutcome::AuditionInUse);
    }
    let path = reservation_path(base_dir, project_hash, pre_iid);

    // G-115-366 (A): atomic claim = tempfile + hard_link。final(枠) は link するまで dir entry を
    // 持たない → reserve 進行中に sweep / count が final を観測できない（0-byte/incomplete が final に
    // 出る窓が消滅）。link は EEXIST で原子的に排他（cross-process safe / O_EXCL 同等プリミティブ）。
    // link 後の final は常に完全 JSON を指す inode（parse 必ず成功）。rename は使わない（上書きで
    // 既存 claim を奪うため）。temp は全経路で掃除（orphan temp を残さない）。
    let bytes = serde_json::to_vec(&ReservationFile {
        pre_instance_id: pre_iid.to_string(),
        post_instance_id: post_iid.to_string(),
        reserved_at: now.to_rfc3339(),
        lease_version: RESERVATION_LEASE_VERSION,
    })
    .map_err(std::io::Error::other)?;
    // step 1-2: temp に完全 JSON を write_all → sync_all（fsync）。失敗は temp 掃除して Err（reject）。
    let temp = reserve_build_temp(&dir, pre_iid, &bytes)?;
    // step 3: hard_link(temp → final) で原子 claim（temp は内部で全経路掃除）。
    match reserve_link_claim(&temp, &path)? {
        ReserveOutcome::AlreadyReserved => {
            let owner = read_frame_pair(&path);
            if owner
                .as_ref()
                .is_some_and(|(pre, post)| pre == pre_iid && post == post_iid)
            {
                Ok(ReserveOutcome::AlreadyReserved)
            } else {
                Ok(ReserveOutcome::PreInUse)
            }
        }
        outcome => Ok(outcome),
    }
}

/// G-115-366 (A) step 1-2: temp に完全 JSON を write_all → sync_all（fsync）し、temp path を返す。
/// temp は final と同一 dir（= 同一 fs / hard_link 制約クリア）。名は `.{pair_key}.tmp.{pid}.{seq}`
/// （process 内 atomic 連番 + pid で並行・別プロセスと衝突しない / 拡張子が `.json` でない＝sweep/
/// count が無視する）。write / sync 失敗時は temp を best-effort 掃除して Err（orphan temp を残さない）。
fn reserve_build_temp(dir: &Path, pre_iid: &str, bytes: &[u8]) -> std::io::Result<PathBuf> {
    crate::atomic_claim::build_claim_temp(dir, &pre_owner_key(pre_iid), bytes)
}

/// G-115-366 (A) step 3: `hard_link(temp → final)` で原子 claim。
/// - Ok → 本呼び出しが枠を作った（final は完全内容 inode）→ [`ReserveOutcome::Created`]。
/// - EEXIST → 既占有 → [`ReserveOutcome::AlreadyReserved`]。
/// - その他 Err → reject（Created を返さない）。
///
/// temp は全経路で unlink（final は link 済＝temp 削除に影響されない / 未 link でも orphan を残さない）。
fn reserve_link_claim(temp: &Path, final_path: &Path) -> std::io::Result<ReserveOutcome> {
    match crate::atomic_claim::link_claim(temp, final_path)? {
        crate::atomic_claim::ClaimOutcome::Created => Ok(ReserveOutcome::Created),
        crate::atomic_claim::ClaimOutcome::AlreadyClaimed => Ok(ReserveOutcome::AlreadyReserved),
    }
}

/// pairing 枠を解放する（ファイル削除）。payload が同じ POST owner の場合だけ削除する。
/// 古い POST の遅延 cleanup が、同じ PRE を再取得した新 owner の枠を消すことはない。
pub fn release_pairing(base_dir: &Path, project_hash: &str, pre_iid: &str, post_iid: &str) {
    let dir = reservation_dir(base_dir, project_hash);
    let Ok(_project_lock) = ProjectLock::acquire(&dir) else {
        return;
    };
    let path = reservation_path(base_dir, project_hash, pre_iid);
    if read_frame_pair(&path)
        .as_ref()
        .is_some_and(|(pre, post)| pre == pre_iid && post == post_iid)
    {
        let _ = crate::atomic_file::durable::entry::remove_file(path);
    }
}

/// Refresh one active reservation without rewriting JSON or enumerating any directory.
/// The owner check and mtime update happen while holding the project registry lock. A failed
/// refresh never stops Record; it merely allows a later explicit Record to reclaim the lease.
pub fn refresh_pairing(base_dir: &Path, project_hash: &str, pre_iid: &str, post_iid: &str) -> bool {
    refresh_pairing_at(base_dir, project_hash, pre_iid, post_iid, SystemTime::now())
}

fn refresh_pairing_at(
    base_dir: &Path,
    project_hash: &str,
    pre_iid: &str,
    post_iid: &str,
    modified: SystemTime,
) -> bool {
    let dir = reservation_dir(base_dir, project_hash);
    let Ok(_project_lock) = ProjectLock::acquire(&dir) else {
        return false;
    };
    let path = reservation_path(base_dir, project_hash, pre_iid);
    let Ok(mut file) = OpenOptions::new().read(true).write(true).open(path) else {
        return false;
    };
    let mut bytes = Vec::new();
    if file.read_to_end(&mut bytes).is_err() {
        return false;
    }
    let Ok(frame) = serde_json::from_slice::<ReservationFile>(&bytes) else {
        return false;
    };
    if frame.lease_version < RESERVATION_LEASE_VERSION
        || frame.pre_instance_id != pre_iid
        || frame.post_instance_id != post_iid
    {
        return false;
    }
    file.set_times(FileTimes::new().set_modified(modified))
        .is_ok()
}

/// G-115-365 (2): cap の真実源。`{project_hash}/record_reservation/` 配下に**物理的に存在する**
/// 枠ファイル（`.json`）の数を数える（= distinct pairing 数 / 第二の独立 count を持たない）。
/// **parse は一切しない**ため、内容が壊れた/書込途中の枠も「存在」側で数える（under-count しない）。
/// **TTL を差し引かない**（古い枠も存在すれば数える）。孤児回収は sweep の責務であって count ではない。
/// B-128 (G-115-370 / C3): quarantine 枠（`_q_` を含む / restore 攻撃値の wall 畳み込み結果）は
/// **正規 cap に数えない**。攻撃者が traversal 値で cap を消費（DoS）/ bypass することを構造的に防ぐ。
pub fn count_frames(base_dir: &Path, project_hash: &str) -> usize {
    let dir = reservation_dir(base_dir, project_hash);
    let Ok(entries) = fs::read_dir(&dir) else {
        return 0;
    };
    entries
        .flatten()
        .filter(|e| e.path().extension().and_then(|x| x.to_str()) == Some("json"))
        .filter(|e| {
            // quarantine 枠（攻撃値）は cap 対象外。valid UUID 枠名は `_q_` を含まないため誤除外しない。
            e.path()
                .file_stem()
                .and_then(|s| s.to_str())
                .map(|stem| !crate::path_identity::is_quarantine_component(stem))
                .unwrap_or(true)
        })
        .count()
}

/// 枠の (pre, post) instance_id。parse 不能は None。
fn read_frame_pair(path: &Path) -> Option<(String, String)> {
    let rf = read_frame(path)?;
    Some((rf.pre_instance_id, rf.post_instance_id))
}

fn read_frame(path: &Path) -> Option<ReservationFile> {
    let bytes = fs::read(path).ok()?;
    serde_json::from_slice(&bytes).ok()
}

/// G-115-366 (B): 枠ファイルの mtime が `now` から [`RESERVATION_TTL_SECS`] を超えて古いか。
/// parse 不能枠の grace 判定に使う（reserved_at が読めないため mtime を age 代理にする）。
/// mtime 取得不能 / 未来 mtime（負 age）は保守側 false（= 回収しない / 保持）。grace 窓は Some
/// アームの `age > RESERVATION_TTL_SECS` と同一に揃える。
fn frame_mtime_age_exceeds_grace(path: &Path, now: DateTime<Utc>) -> bool {
    let Ok(meta) = fs::metadata(path) else {
        return false;
    };
    let Ok(modified) = meta.modified() else {
        return false;
    };
    let modified: DateTime<Utc> = modified.into();
    now.signed_duration_since(modified).num_seconds() > RESERVATION_TTL_SECS
}

/// pairing に対応する active+fresh marker（PRE か POST のどちらか）が存在するか。
/// `{base}/{ph}/{pre}/pre/*.json(.partial)` か `{base}/{ph}/{post}/post/*.json(.partial)` に
/// status=Active かつ heartbeat fresh があれば true（= 録音継続中）。sweep が長時間 Record の枠を
/// 誤回収しないために使う。
fn pairing_has_fresh_marker(
    base_dir: &Path,
    project_hash: &str,
    pre_iid: &str,
    post_iid: &str,
    now: DateTime<Utc>,
) -> bool {
    // B-128 (G-115-370): within-base wall。pre_iid/post_iid は枠ファイル**内容**（raw）由来のため、
    // marker 探索 path に出る前に guard する（攻撃値枠の read-traversal 防止）。valid/safe 値は無改変。
    let ph =
        crate::path_identity::guard_path_component(project_hash, "reservation.marker.project_hash");
    let pre = crate::path_identity::guard_path_component(pre_iid, "reservation.marker.pre");
    let post = crate::path_identity::guard_path_component(post_iid, "reservation.marker.post");
    let proj = base_dir.join(&*ph);
    role_dir_has_fresh_marker(&proj.join(&*pre).join(PluginDataRole::Pre.dir_name()), now)
        || role_dir_has_fresh_marker(
            &proj.join(&*post).join(PluginDataRole::Post.dir_name()),
            now,
        )
}

fn role_dir_has_fresh_marker(dir: &Path, now: DateTime<Utc>) -> bool {
    let Ok(entries) = fs::read_dir(dir) else {
        return false;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if !is_record_marker_candidate(&path) {
            continue;
        }
        if let Ok(bytes) = fs::read(&path) {
            if let Ok(file) = serde_json::from_slice::<PluginDataFile>(&bytes) {
                if file.status == Status::Active
                    && crate::exclusion::is_heartbeat_fresh(
                        &file.heartbeat,
                        now,
                        RESERVATION_TTL_SECS,
                    )
                {
                    return true;
                }
            }
        }
    }
    false
}

fn is_record_marker_candidate(path: &Path) -> bool {
    path.file_name()
        .and_then(|name| name.to_str())
        .map(|name| name.ends_with(".json") || name.ends_with(".json.partial"))
        .unwrap_or(false)
}

/// 孤児 reservation 枠を `base_dir` 全 project_hash 横断で回収する（B-103/B-119 startup sweep 合流）。
/// G-115-365/366: 回収条件 = 枠 age > [`RESERVATION_TTL_SECS`]（収録開始→writer_start 窓の grace）**かつ**
/// その pairing に fresh active marker が無い（= 録音継続していない / crash・終了）。長時間 Record
/// （marker fresh）は age 超過でも保持する（pure-age 回収による誤剥がしを防ぐ）。reserved_at parse
/// 不能の枠は **mtime grace 超過のときのみ**回収する（G-115-366 (B) / 最近 mtime の枠は保持）。
/// **live count（[`count_frames`]）には一切干渉しない。**
pub fn sweep_stale_reservations_in(base_dir: &Path, now: DateTime<Utc>) -> usize {
    let mut removed = 0usize;
    let Ok(projects) = fs::read_dir(base_dir) else {
        return 0;
    };
    for project in projects.flatten() {
        let project_path = project.path();
        let Some(ph) = project_path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        let ph = ph.to_string();
        removed += reclaim_stale_project_reservations(base_dir, &ph, now);
    }
    removed
}

/// Reclaim only the current project's bounded reservation registry. New lease-v2 files are
/// decided exclusively by their exact mtime. Legacy files retain the old marker compatibility
/// check, but only during an explicit Record and never from startup, UI polling or a timer.
pub fn reclaim_stale_project_reservations(
    base_dir: &Path,
    project_hash: &str,
    now: DateTime<Utc>,
) -> usize {
    let dir = reservation_dir(base_dir, project_hash);
    let Ok(_project_lock) = ProjectLock::acquire(&dir) else {
        return 0;
    };
    reclaim_stale_project_reservations_unlocked(base_dir, project_hash, now)
}

pub(crate) fn reclaim_stale_project_reservations_unlocked(
    base_dir: &Path,
    project_hash: &str,
    now: DateTime<Utc>,
) -> usize {
    let dir = reservation_dir(base_dir, project_hash);
    let Ok(entries) = fs::read_dir(&dir) else {
        return 0;
    };
    let mut removed = 0;
    for entry in entries.flatten() {
        let path = entry.path();
        if path.extension().and_then(|e| e.to_str()) != Some("json") {
            continue;
        }
        if !frame_mtime_age_exceeds_grace(&path, now) {
            continue;
        }
        let reclaim = match read_frame(&path) {
            Some(frame) if frame.lease_version >= RESERVATION_LEASE_VERSION => true,
            Some(frame) => !pairing_has_fresh_marker(
                base_dir,
                project_hash,
                &frame.pre_instance_id,
                &frame.post_instance_id,
                now,
            ),
            None => true,
        };
        if reclaim && crate::atomic_file::durable::entry::remove_file(&path).is_ok() {
            removed += 1;
        }
    }
    removed
}

/// [`sweep_stale_reservations_in`] の本番用 wrapper（現在時刻で評価）。
pub fn sweep_stale_reservations(base_dir: &Path) -> usize {
    sweep_stale_reservations_in(base_dir, Utc::now())
}

#[cfg(test)]
#[path = "reservation_tests.rs"]
mod tests;

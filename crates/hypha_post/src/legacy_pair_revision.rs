//! Plain legacy-editor binding revision, independent of host admission or AUDIO Thread.
use super::*;

/// The legacy binding revision and the exact `(selector, claim-time bits)` it stands for. Every
/// writer that moves the revision records the tuple under the selector write guard, so a restore
/// is compared with the live binding rather than with the previous initialize (v392g ⑤).
pub(super) struct LegacyPairRevision {
    value: AtomicU64,
    restores: AtomicU64,
    checked_restore: AtomicU64,
    committed: Mutex<Option<(String, u64)>>,
    unsettled_reads: AtomicU64,
    /// A selector restored while Record was armed and the live tuple it was held against; applied
    /// at the next initialize outside Record only if no newer binding came first (v392l).
    held: Mutex<Option<HeldRestore>>,
}

impl LegacyPairRevision {
    pub(super) fn new(value: u64) -> Self {
        Self {
            value: AtomicU64::new(value),
            restores: AtomicU64::new(0),
            checked_restore: AtomicU64::new(0),
            committed: Mutex::new(None),
            unsettled_reads: AtomicU64::new(0),
            held: Mutex::new(None),
        }
    }

    pub(super) fn load(&self, order: Ordering) -> u64 {
        self.value.load(order)
    }

    fn restore_pending(&self) -> bool {
        self.restores.load(Ordering::Acquire) != self.checked_restore.load(Ordering::Acquire)
    }

    fn committed(&self) -> std::sync::MutexGuard<'_, Option<(String, u64)>> {
        self.committed
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    fn held(&self) -> std::sync::MutexGuard<'_, Option<HeldRestore>> {
        self.held
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
    }
}

/// The recorded tuple is the live selector and timestamp as written. An exact PRE may be selected
/// with an empty name, so an empty name is not normalized (v392i); the release itself writes the
/// timestamp 0 it records, so cleanup that writes 0 again is the same binding.
fn binding_tuple(name: &str, stamp: u64) -> (String, u64) {
    (name.to_owned(), stamp)
}

/// Record the binding the selector writer just published and move the revision. The caller holds
/// the selector write guard, which serializes increments for this legacy engine.
pub(super) fn advance_to(revision: &LegacyPairRevision, name: &str, claimed_at: f64) {
    *revision.committed() = Some(binding_tuple(name, claimed_at.to_bits()));
    let next = revision.load(Ordering::Relaxed).checked_add(1).unwrap_or(1);
    revision.value.store(next, Ordering::Release);
}

/// POST の保存キーは従来どおり。2欄を個別の PersistentField にすると、
/// 先に復元した欄が現在値と同じとき旧 IO がその間に選択を解除できる。
pub(super) struct PairFields {
    pub(super) name: Arc<RwLock<String>>,
    pub(super) claimed_at: Arc<RwLock<f64>>,
    pub(super) revision: Arc<LegacyPairRevision>,
}

impl Default for PairFields {
    fn default() -> Self {
        Self {
            name: Arc::default(),
            claimed_at: Arc::default(),
            revision: Arc::new(LegacyPairRevision::new(1)),
        }
    }
}

use nih_plug::params::persist::{deserialize_field, serialize_field};
use std::collections::BTreeMap;

// SAFETY: 保存専用であり、ホストへパラメータのポインタを渡さない。
unsafe impl Params for PairFields {
    fn param_map(&self) -> Vec<(String, ParamPtr, String)> {
        Vec::new()
    }

    fn serialize_fields(&self) -> BTreeMap<String, String> {
        let name = self.name.read().unwrap_or_else(|e| e.into_inner());
        let clock = self.claimed_at.read().unwrap_or_else(|e| e.into_inner());
        let mut fields = BTreeMap::new();
        if let Ok(value) = serialize_field(&*name) {
            fields.insert("pair_pre_name".into(), value);
        }
        if let Ok(value) = serialize_field(&*clock) {
            fields.insert("pair_claimed_at".into(), value);
        }
        fields
    }

    fn deserialize_fields(&self, fields: &BTreeMap<String, String>) {
        let name = fields
            .get("pair_pre_name")
            .and_then(|s| deserialize_field(s).ok());
        let stamp = fields
            .get("pair_claimed_at")
            .and_then(|s| deserialize_field(s).ok());
        self.restore(name, stamp, || {});
    }
}

impl PairFields {
    fn restore(&self, name: Option<String>, stamp: Option<f64>, between: impl FnOnce()) {
        if name.is_none() && stamp.is_none() {
            return;
        }
        let mut selector = self.name.write().unwrap_or_else(|e| e.into_inner());
        let mut clock = self.claimed_at.write().unwrap_or_else(|e| e.into_inner());
        self.revision.restores.fetch_add(1, Ordering::Release);
        if let Some(name) = name {
            *selector = name;
            self.name.clear_poison();
        }
        between();
        if let Some(stamp) = stamp {
            *clock = stamp;
            self.claimed_at.clear_poison();
        }
    }
}

struct HeldRestore {
    restored: (String, u64),
    over: (String, u64),
    selection: u64,
    restore: u64,
}

pub(super) fn checkpoint_or_hold(
    params: &HyphaPostParams,
    latched: &Mutex<Option<LatchedPre>>,
    recording: bool,
) {
    let pair = &params.pair;
    checkpoint_or_hold_restored(
        &pair.name,
        &pair.claimed_at,
        latched,
        &pair.revision,
        recording,
        || {},
    );
}

// GUI・解放と同じ順で錠を取り、比較、適用、世代の確定まで離さない。
fn checkpoint_or_hold_restored(
    name: &RwLock<String>,
    claimed_at: &RwLock<f64>,
    latched: &Mutex<Option<LatchedPre>>,
    revision: &LegacyPairRevision,
    recording: bool,
    before_apply: impl FnOnce(),
) {
    let Ok(mut selector) = name.write() else {
        return;
    };
    let mut clock = claimed_at.write().unwrap_or_else(|e| e.into_inner());
    let live = revision.committed().clone();
    let selection = revision.load(Ordering::Acquire);
    let restore = revision.restores.load(Ordering::Acquire);
    let sanitized = sanitize_name(&selector);
    let renamed = *selector != sanitized;
    let mut restored = (sanitized, clock.to_bits());
    if let (Some(live), true) = (live.as_ref(), recording) {
        selector.clone_from(&live.0);
        *clock = f64::from_bits(live.1);
        claimed_at.clear_poison();
        if &restored != live {
            *revision.held() = Some(HeldRestore {
                restored,
                over: live.clone(),
                selection,
                restore,
            });
        } else if revision.restore_pending() {
            // 同じ値の明示復元も直前の預かりに優先する。
            *revision.held() = None;
        }
    } else {
        let held = revision.held().take();
        if let Some(held) = held.filter(|h| {
            h.selection == selection
                && h.restore == restore
                && live.as_ref() == Some(&h.over)
                && restored == h.over
        }) {
            before_apply();
            restored = held.restored;
            *clock = f64::from_bits(restored.1);
            claimed_at.clear_poison();
        }
        selector.clone_from(&restored.0);
        if renamed || live.as_ref() != Some(&restored) {
            let mut exact = latched.lock().unwrap_or_else(|e| e.into_inner());
            if exact.as_ref().is_some_and(|pre| pre.name != restored.0) {
                *exact = None;
            }
            advance_to(revision, &selector, *clock);
        }
    }
    revision.checked_restore.store(restore, Ordering::Release);
}

/// 未確認の復元、書込み中、未確定の組は観測ごとに異なる値で返す。
pub(super) fn generation_for_io(
    revision: &LegacyPairRevision,
    name: &RwLock<String>,
    claimed_at: &RwLock<f64>,
) -> u64 {
    let value = revision.load(Ordering::Acquire);
    let settled = name.try_read().ok().is_some_and(|selector| {
        let stamp = match claimed_at.try_read() {
            Ok(clock) => clock.to_bits(),
            Err(std::sync::TryLockError::Poisoned(clock)) => clock.into_inner().to_bits(),
            Err(std::sync::TryLockError::WouldBlock) => return false,
        };
        !revision.restore_pending()
            && revision.committed.try_lock().ok().is_some_and(|committed| {
                committed.as_ref() == Some(&binding_tuple(&selector, stamp))
            })
    });
    if settled && revision.load(Ordering::Acquire) == value {
        return value;
    }
    let read = revision.unsettled_reads.fetch_add(1, Ordering::Relaxed);
    kirin_measure::PAIR_GENERATION_UNSETTLED_BIT
        | (read & !kirin_measure::PAIR_GENERATION_UNSETTLED_BIT)
}

pub(super) fn generation_fn(
    revision: &Arc<LegacyPairRevision>,
    params: &HyphaPostParams,
) -> kirin_measure::PairBindingGenerationFn {
    let revision = Arc::clone(revision);
    let (name, claimed_at) = (
        Arc::clone(&params.pair.name),
        Arc::clone(&params.pair.claimed_at),
    );
    Arc::new(move || generation_for_io(&revision, &name, &claimed_at))
}

pub(super) fn same_exact(a: Option<&LatchedPre>, b: Option<&LatchedPre>) -> bool {
    a.zip(b).is_some_and(|(a, b)| {
        a.instance_id == b.instance_id && a.project_dir == b.project_dir && a.pre_json == b.pre_json
    })
}

pub(super) fn release_callback(
    record: &Arc<RecordStateMachine>,
    name: &Arc<RwLock<String>>,
    claimed_at: &Arc<RwLock<f64>>,
    recording_pre: &Arc<Mutex<Option<String>>>,
    latched: &Arc<Mutex<Option<LatchedPre>>>,
    revision: &Arc<LegacyPairRevision>,
) -> kirin_measure::ReleasePairBindingIfCurrentFn {
    let (record, name, claimed_at, recording_pre, latched, revision) = (
        Arc::clone(record),
        Arc::clone(name),
        Arc::clone(claimed_at),
        Arc::clone(recording_pre),
        Arc::clone(latched),
        Arc::clone(revision),
    );
    Arc::new(move |expected_name, expected_revision| {
        if record.is_recording() {
            return false;
        }
        let Ok(mut selector) = name.try_write() else {
            return false;
        };
        if selector.as_str() != expected_name
            || revision.load(Ordering::Acquire) != expected_revision
        {
            return false;
        }
        // Restored fields not yet checkpointed are a newer binding than this revision. The clock
        // stays write-locked from this comparison to the reset, so a restore cannot slip between.
        let mut clock = claimed_at
            .write()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        let stamp = clock.to_bits();
        if revision.restore_pending()
            || revision.committed().as_ref() != Some(&binding_tuple(&selector, stamp))
        {
            return false;
        }
        let Ok(mut recording) = recording_pre.lock() else {
            return false;
        };
        let Ok(mut exact) = latched.lock() else {
            return false;
        };
        if record.is_recording() || exact.is_none() {
            return false;
        }
        selector.clear();
        *recording = None;
        *exact = None;
        // The released binding has no claim time; reset it under the same guards so the
        // recorded tuple and the visible timestamp agree before any cleanup runs.
        *clock = 0.0;
        claimed_at.clear_poison();
        drop(clock);
        advance_to(&revision, "", 0.0);
        true
    })
}

#[cfg(test)]
#[path = "legacy_pair_revision_tests.rs"]
mod tests;

//! Exact DAW-sample join for the always-on POST−PRE TIME history.
//!
//! PRE publishes a bounded tail from its Meter Session on the existing IO thread. POST reads the
//! exact latched PRE path and subtracts only points whose presentation source and sample endpoint
//! are unique on both sides. Missing, repeated, malformed, or cross-runtime facts stay absent.

use std::collections::{HashMap, HashSet, VecDeque};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};

use serde::{Deserialize, Serialize};

#[path = "meter_pair_observation.rs"]
mod pair_observation;
#[path = "meter_history_publisher.rs"]
mod publisher;
#[path = "w5_level_exchange.rs"]
mod w5_exchange;
#[path = "w5_level_reader.rs"]
pub mod w5_level_reader;
use pair_observation::DeltaHistoryState;
#[path = "time_join_diagnostic.rs"]
mod time_join_diagnostic;
#[path = "time_pair_observation.rs"]
mod time_pair;
use time_join_diagnostic::Stage as JoinStage;
use time_pair::TimePublication;
pub use time_pair::{SoundPairPoint, TimeComparisonReason, TimeComparisonView};
#[path = "chain_observation.rs"]
pub mod chain;
#[path = "meter_chain_join.rs"]
mod chain_join;
#[path = "meter_content_wire.rs"]
mod content_wire;
#[path = "time_exchange_access.rs"]
mod time_access;
#[path = "meter_time_retention.rs"]
mod time_retention;
use content_wire::ContentWirePoint;
#[path = "meter_history_wire.rs"]
mod wire;
use wire::{pass_at, read_pre_identity, read_publication, PairKey, Publication, WirePoint};

use crate::meter_history::MeterHistory;
use crate::plugin_data::MeasurementLayout;
use crate::{
    CaptureClockSource, MeasureResult, MeterHistoryAux, MeterHistoryEntry, MeterHistoryResolution,
    MeterSession,
};

pub const METER_HISTORY_EXCHANGE_FILE: &str = "meter_history.json";
/// One same-version PRE/POST envelope for TIME and qualified content observations. An older
/// peer is rejected as a unit; no cross-version comparison or partial TIME claim is inferred.
/// 10: every complete TIME cell carries its timing evidence (`PairTiming`, B17).
pub const METER_HISTORY_EXCHANGE_SCHEMA: u8 = 10;
pub const METER_HISTORY_EXCHANGE_POINTS: usize = 32;
const LOCAL_JOIN_POINTS: usize = METER_HISTORY_EXCHANGE_POINTS * 2;
const MAX_EXCHANGE_BYTES: u64 = 64 * 1024;
const JOINED_POINT_CAPACITY: usize = crate::HISTORY_10_HZ_CAPACITY;

/// The host/API evidence behind the optional exact comparison clock. A wrapper source alone
/// does not identify its host's PDC semantics. Unknown remains the default for every caller.
pub const CLOCK_POLICY_UNKNOWN: u8 = 0;
pub const CLOCK_POLICY_STUDIO_PRO_812_WINDOWS_VST3: u8 = 1;

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct MeterHistoryTarget {
    pub pre_instance_id: String,
    pub pre_json: PathBuf,
    pub instance_dir: PathBuf,
    post_binding: Option<PostBindingProvenance>,
}

#[derive(Clone, Debug, Eq, Hash, PartialEq)]
struct PostBindingProvenance {
    pair_owner_id: String,
    post_instance_id: String,
    generation: u64,
    claimed_at_bits: u64,
}

impl MeterHistoryTarget {
    pub fn from_pre_json(pre_instance_id: String, pre_json: &Path) -> Option<Self> {
        (pre_json.file_name()?.to_str()? == "pre.json").then_some(Self {
            pre_instance_id,
            instance_dir: pre_json.parent()?.to_path_buf(),
            pre_json: pre_json.to_path_buf(),
            post_binding: None,
        })
    }

    /// Bind a confirmed PRE locator to the exact POST engine selection. A repeated selection
    /// of the same PRE path is a new comparison, not a continuation of the previous history.
    pub fn with_post_binding(
        mut self,
        pair_owner_id: &str,
        post_instance_id: &str,
        generation: u64,
        claimed_at: f64,
    ) -> Option<Self> {
        if !crate::path_identity::is_path_safe_component(pair_owner_id)
            || !crate::path_identity::is_path_safe_component(post_instance_id)
            || generation == 0
            || !claimed_at.is_finite()
            || claimed_at <= 0.0
        {
            return None;
        }
        self.post_binding = Some(PostBindingProvenance {
            pair_owner_id: pair_owner_id.into(),
            post_instance_id: post_instance_id.into(),
            generation,
            claimed_at_bits: claimed_at.to_bits(),
        });
        Some(self)
    }
}

#[path = "meter_pair_heading_name.rs"]
mod heading_name;

pub struct MeterDeltaHistoryExchange {
    sample_rate: u32,
    layout: MeasurementLayout,
    clock_policy: AtomicU8,
    meter_session: Arc<Mutex<MeterSession>>,
    delta: Mutex<DeltaHistoryState>,
    publisher: Mutex<publisher::HistoryPublisher>,
    pair_heading: Mutex<Option<heading_name::PairHeading>>,
    time_authority: AtomicU64,
    time_post_span: Arc<AtomicU64>,
    time_join_diagnostic: Mutex<time_join_diagnostic::Trace>,
}

impl MeterDeltaHistoryExchange {
    pub fn new(sample_rate: u32, meter_session: Arc<Mutex<MeterSession>>) -> Arc<Self> {
        // layout は session から読む。引数で二重に渡すと、渡し間違いが「違う map なのに一致」を
        // 作れてしまう。ここで 1 度だけ lock する（生成直後で競合しない）。
        let layout = MeasurementLayout::new(lock_recover(&meter_session).layout());
        let time_post_span = time_access::initial_span(&meter_session);
        Arc::new(Self {
            sample_rate,
            layout,
            time_authority: AtomicU64::new(1),
            time_post_span,
            clock_policy: AtomicU8::new(CLOCK_POLICY_UNKNOWN),
            meter_session,
            delta: Mutex::new(DeltaHistoryState::default()),
            publisher: Mutex::new(publisher::HistoryPublisher::default()),
            pair_heading: Mutex::default(),
            time_join_diagnostic: Mutex::default(),
        })
    }

    /// Non-RT setup only, before either endpoint starts publishing. An unknown value is never
    /// promoted to an observed host policy. Caller must bind this to the exact executable build
    /// and active plugin wrapper, not to the presence of a raw optional latency value.
    pub fn set_clock_policy(&self, policy: u8) {
        self.clock_policy.store(
            if policy == CLOCK_POLICY_STUDIO_PRO_812_WINDOWS_VST3 {
                policy
            } else {
                CLOCK_POLICY_UNKNOWN
            },
            Ordering::Release,
        );
    }

    fn clock_policy(&self) -> u8 {
        self.clock_policy.load(Ordering::Acquire)
    }

    pub fn service_pre_endpoint(
        &self,
        pre_instance_id: &str,
        daw_session_id: &str,
        watch_owner_id: &str,
        instance_dir: &Path,
    ) -> Result<(), String> {
        self.publisher
            .try_lock()
            .map_err(|_| "history publisher busy".to_string())?
            .publish(
                self,
                pre_instance_id,
                daw_session_id,
                watch_owner_id,
                instance_dir,
            )
    }

    pub fn service_post_endpoint(&self, target: Option<MeterHistoryTarget>) {
        let mut trace = time_join_diagnostic::Attempt::begin(&self.time_join_diagnostic);
        let Some(target) = target else {
            self.observe_pair_heading(None);
            lock_recover(&self.delta).clear_pair();
            return;
        };
        if let Some(binding) = &target.post_binding {
            self.set_pair_authority_revision(binding.generation);
            if binding.generation != self.time_authority_revision() {
                if let Some(t) = trace.as_mut() {
                    t.stage = JoinStage::AuthorityChanged;
                }
                return;
            }
        }
        if let Some(t) = trace.as_mut() {
            t.stage = JoinStage::PreMissing;
        }
        lock_recover(&self.delta).clear_if_different_target(&target);
        let Ok(identity) = read_pre_identity(&target.pre_json) else {
            self.observe_pair_heading(None);
            let mut delta = lock_recover(&self.delta);
            delta.w5 = None;
            delta.time.fail_without_pre(TimeComparisonReason::Missing);
            return;
        };
        self.observe_pair_heading(heading_name::PairHeading::from_read(&target, &identity));
        if identity.instance_id != target.pre_instance_id || identity.watch_owner_id.is_empty() {
            if let Some(t) = trace.as_mut() {
                t.stage = JoinStage::PreIdentityChanged;
            }
            let mut delta = lock_recover(&self.delta);
            delta.w5 = None;
            delta
                .time
                .fail_without_pre(TimeComparisonReason::Incompatible);
            return;
        }
        // An owner replacement invalidates history before the replacement publishes a file.
        lock_recover(&self.delta).bind(PairKey {
            instance_id: target.pre_instance_id.clone(),
            instance_dir: target.instance_dir.clone(),
            owner_id: identity.watch_owner_id.clone(),
            daw_session_id: identity.daw_session_id.clone(),
            post_binding: target.post_binding.clone(),
        });
        if identity.signal_state != "active" {
            if let Some(t) = trace.as_mut() {
                t.stage = JoinStage::PreNotStarted;
            }
            let mut delta = lock_recover(&self.delta);
            delta.w5 = None;
            delta.time.fail_without_pre(TimeComparisonReason::Stopped);
            return;
        }
        let Ok(mut publication) = read_publication(&target.instance_dir) else {
            let mut delta = lock_recover(&self.delta);
            delta.w5 = None;
            delta.time.fail_without_pre(TimeComparisonReason::Missing);
            return;
        };
        if !publication.valid_for(&identity, self.sample_rate, &self.layout) {
            if let Some(t) = trace.as_mut() {
                t.stage = JoinStage::PublicationInvalid;
            }
            let mut delta = lock_recover(&self.delta);
            delta.w5 = None;
            if publication.left_by_another_owner(&identity, self.sample_rate, &self.layout) {
                delta.time.wait_for_pre();
            } else {
                delta
                    .time
                    .fail_without_pre(TimeComparisonReason::Incompatible);
            }
            return;
        }
        publication.suppress_mixed_psr();
        let w5_peer = w5_exchange::read(&target, &identity);
        let Ok(session) = self.meter_session.try_lock() else {
            if let Some(t) = trace.as_mut() {
                t.stage = JoinStage::WorkerBusy;
            }
            return;
        };
        let w5 = w5_exchange::pair(
            w5_peer.as_ref(),
            publication
                .time
                .as_ref()
                .filter(|time| time.valid())
                .and_then(|time| time.points.last()),
            session.latest_w5_measurement(),
            session.time_raw_latest(),
            &target,
            std::time::Instant::now(),
        );
        let local = session.recent_history(MeterHistoryResolution::Hz10, LOCAL_JOIN_POINTS);
        let snapshot = session.snapshot();
        let raw = session.time_raw_tail(LOCAL_JOIN_POINTS);
        let passes = session.recent_passes();
        if let Some(t) = trace.as_mut() {
            t.run = raw.last().map(|local| {
                (
                    local.wire.span.token,
                    local.wire.run,
                    self.time_authority_revision(),
                )
            });
            t.stage = JoinStage::PostNotStarted;
        }
        let local_span = session.time_source_span();
        let incarnation = session.history_publication_revision().0;
        let local_content: Vec<_> = session
            .recent_content_windows(LOCAL_JOIN_POINTS)
            .into_iter()
            .map(|point| {
                ContentWirePoint::from_observation(
                    point,
                    snapshot.measurement_epoch,
                    incarnation,
                    snapshot.generation,
                )
            })
            .collect();
        drop(session);
        let mut prepared_time_history = self.prepare_time_history(publication.time.as_ref());
        let mut delta = lock_recover(&self.delta);
        if target
            .post_binding
            .as_ref()
            .is_some_and(|p| p.generation != self.time_authority_revision())
            || local_span.token != self.time_post_span_token()
        {
            if let Some(t) = trace.as_mut() {
                t.stage = JoinStage::AuthorityChanged;
            }
            return;
        }
        delta.bind(PairKey {
            instance_id: target.pre_instance_id,
            instance_dir: target.instance_dir,
            owner_id: identity.watch_owner_id,
            daw_session_id: identity.daw_session_id,
            post_binding: target.post_binding,
        });
        // This supplements only the explicitly incompatible legacy clock, never an active
        // old comparison or a stopped, unknown, or unrelated measurement.
        delta.w5 = w5.filter(|_| {
            publication
                .time
                .as_ref()
                .is_some_and(|time| time.clock_proven(&raw) != Some(true))
        });
        delta.chain.begin(
            &publication,
            &local_content,
            &snapshot,
            incarnation,
            self.clock_policy(),
        );
        delta
            .chain
            .ingest(&publication.content_windows, &local_content);
        // Qualified publications share producer clock admission with legacy history. Bare,
        // unassigned-epoch history retains its existing separate contract.
        // A stop retires one side's current points first. That is no clock evidence at all, so the
        // measured history stays; only two present clocks that disagree retire it.
        match publication.time.as_ref().map(|t| t.clock_proven(&raw)) {
            None | Some(Some(true)) => delta.ingest_published(&publication, &local, &passes),
            Some(None) => {}
            Some(Some(false)) => delta.history.reset(),
        }
        if publication.time.is_some() {
            delta.ingest_time(publication.time.as_ref(), &raw, &mut prepared_time_history);
            if let Some(t) = trace.as_mut() {
                t.stage = delta.time.join_diagnostic;
                t.origin_facts = delta.time.origin_facts;
            }
        } else {
            // A current PRE (it names its PSR window) has only not declared its time yet. A build
            // without TIME never will.
            if publication.psr_window_ms == Some(3000) {
                delta.time.wait_for_pre();
            } else {
                delta
                    .time
                    .fail_without_pre(TimeComparisonReason::Incompatible);
            }
            if let Some(t) = trace.as_mut() {
                t.stage = JoinStage::PublicationInvalid;
            }
        }
        delta.chain.finish();
    }

    // Pair selection retires the old authority synchronously, before the IO
    // worker can replace its cached history. Both legacy-format UI readers
    // must stop returning that old pair's rows as soon as authority changes.
    fn current_pair_rows(
        &self,
        read: impl FnOnce(&MeterHistory) -> Vec<MeterHistoryEntry>,
    ) -> Vec<MeterHistoryEntry> {
        let delta = lock_recover(&self.delta);
        let expected = delta
            .pair_key()
            .and_then(|pair| pair.post_binding.as_ref())
            .map_or(0, |binding| binding.generation);
        if self.time_authority_revision() != expected {
            return Vec::new();
        }
        let rows = read(&delta.history);
        if self.time_authority_revision() != expected {
            return Vec::new();
        }
        rows
    }

    pub fn recent(
        &self,
        resolution: MeterHistoryResolution,
        max_entries: usize,
    ) -> Vec<MeterHistoryEntry> {
        self.current_pair_rows(|history| history.recent(resolution, max_entries))
    }

    pub fn recent_decimated(
        &self,
        resolution: MeterHistoryResolution,
        max_entries: usize,
        max_output: usize,
    ) -> Vec<MeterHistoryEntry> {
        self.current_pair_rows(|history| {
            history.recent_decimated(resolution, max_entries, max_output)
        })
    }

    pub fn reset(&self) {
        lock_recover(&self.delta).reset();
    }

    /// Explicit comparison audition ends a chain observation binding, not a Meter Session.
    pub fn clear_chain(&self) {
        let mut delta = lock_recover(&self.delta);
        let binding = delta.chain.history.binding.wrapping_add(1).max(1);
        delta.chain.clear(binding);
    }

    /// UI-only, nonblocking; unchanged revision does not clone the bounded batch.
    pub fn chain_snapshot(
        &self,
        known_revision: u64,
        snapshot: &crate::MeterSessionSnapshot,
    ) -> Option<chain::Snapshot> {
        self.chain_snapshot_limit(known_revision, snapshot, chain::CAPACITY)
    }

    /// UI-only. Small editors request the newest point, not a 600-point history clone.
    pub fn chain_snapshot_limit(
        &self,
        known_revision: u64,
        snapshot: &crate::MeterSessionSnapshot,
        limit: usize,
    ) -> Option<chain::Snapshot> {
        let mut delta = self.delta.try_lock().ok()?;
        let bound = delta
            .pair_key()
            .and_then(|pair| pair.post_binding.as_ref())
            .map_or(0, |binding| binding.generation);
        if self.time_authority_revision() == bound {
            delta.chain.progress(snapshot);
            let next = delta.chain.history.snapshot_limit(known_revision, limit);
            if self.time_authority_revision() == bound {
                return next;
            }
        }
        // A missing packet would leave the editor's previous CHAIN points drawn.
        delta.chain.retire_pair();
        delta.chain.history.snapshot_limit(known_revision, limit)
    }
}

fn wire_key(point: &WirePoint) -> (u8, i64) {
    (point.source, point.endpoint_samples)
}

fn history_key(point: &MeterHistoryEntry) -> Option<(u8, i64)> {
    Some((
        exact_source(point.timeline_source)?,
        point.last_timeline_endpoint_samples?,
    ))
}

include!("meter_delta_history_helpers.rs");

#[cfg(test)]
#[path = "meter_delta_history_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "meter_chain_exchange_tests.rs"]
mod chain_exchange_tests;

#[cfg(test)]
#[path = "meter_delta_legacy_tests.rs"]
mod legacy_tests;

//! Exact-pair, renewable optional-analysis exchange between a visible POST and its latched PRE; its transport stays isolated from Watch and Record schemas.

#[cfg(test)]
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use uuid::Uuid;
#[path = "attack_exchange_codec.rs"]
mod attack_codec;
#[path = "attack_exchange_join.rs"]
mod attack_joining;
#[path = "attack_snapshot_exchange.rs"]
mod attack_observation;
pub use attack_observation::{
    AttackContentEvent, AttackMappingProof, AttackObservationView, AttackPairAuthority,
};
#[path = "spectrum_exchange_codec.rs"]
pub(crate) mod codec;
#[path = "spectrum_exchange_control.rs"]
mod control;
#[path = "spectrum_exchange_join.rs"]
mod joining;
#[path = "spectrum_exchange_mid_side.rs"]
mod mid_side;
pub use mid_side::MidSideSpectrumViewSnapshot;
#[path = "perceptual_exchange_codec.rs"]
mod perceptual_codec;
#[path = "spectrum_exchange_post.rs"]
mod post_tick;
#[path = "spectrum_exchange_pre.rs"]
mod pre_tick;
#[path = "spectrum_exchange_view.rs"]
mod view_state;
use crate::absolute_timeline::AbsoluteTimeline;
#[cfg(all(test, not(windows)))]
use crate::analysis_exchange_protocol::request_path;
#[cfg(test)]
use crate::analysis_exchange_protocol::JSON_MAX_BYTES as REQUEST_MAX_BYTES;
use crate::analysis_exchange_protocol::{
    common_future_epoch, read_ready, validated_request, write_ready, write_request, AnalysisReady,
    AnalysisRequest, ValidatedRequest, REQUEST_SCHEMA,
};
#[cfg(test)]
use crate::analysis_exchange_protocol::{read_request, remove_request};
use crate::analysis_lease::AnalysisLease;
use crate::attack_perception::band::AttackBand;
use crate::attack_runtime::{AttackBandResults, AttackPreBand};
use crate::perceptual::PerceptualDifference;
use crate::perceptual_difference_timeline::PerceptualDifferenceTimeline;
use crate::spectrum::SpectrumScope;
use crate::spectrum::{AnalysisViewMode, SpectrumChannelMode, SpectrumDifference, SpectrumFrame};
use crate::spectrum_exchange_worker::SpectrumExchangeWorker;
#[cfg(test)]
use crate::spectrum_runtime::SpectrumClockKind;
use crate::spectrum_runtime::{
    SnapshotIdentity, SpectrumHistory, SpectrumLapOrigin, SpectrumRuntime,
};
use crate::{AttackHistory, AttackPairEvent, AttackRuntime};
use attack_codec::{
    encode_attack_observation_snapshot, read_attack_snapshot, remove_attack_snapshot,
    write_attack_snapshot,
};
use attack_joining::store_joined_attack;
#[cfg(test)]
use codec::{decode_snapshot, SNAPSHOT_MAX_BYTES};
use codec::{encode_snapshot, read_snapshot, remove_snapshot, write_snapshot};
use joining::store_joined_perceptual;
#[cfg(test)]
use joining::{
    exact_perceptual_differences, newest_exact_difference, newest_exact_perceptual_difference,
    store_joined_spectrum,
};
#[cfg(test)]
use perceptual_codec::encode_perceptual_snapshot;
use perceptual_codec::{
    encode_perceptual_snapshot_with_clock, read_perceptual_snapshot, write_perceptual_snapshot,
};
const REQUEST_RENEW_INTERVAL: Duration = Duration::from_millis(500);
pub(crate) const REQUEST_LEASE_MS: i64 = 1_500;
const WARMUP_LIMIT: Duration = Duration::from_secs(2);
const PRESENTATION_HOLD: Duration = Duration::from_millis(REQUEST_LEASE_MS as u64);
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SpectrumTarget {
    pub pre_instance_id: String,
    pub instance_dir: PathBuf,
}

impl SpectrumTarget {
    pub fn from_pre_json(pre_instance_id: String, pre_json: &Path) -> Option<Self> {
        (pre_json.file_name()?.to_str()? == "pre.json").then_some(Self {
            pre_instance_id,
            instance_dir: pre_json.parent()?.to_path_buf(),
        })
    }
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(u8)]
pub enum SpectrumViewStatus {
    #[default]
    Hidden = 0,
    NoPair = 1,
    WarmingUp = 2,
    Active = 3,
    Unavailable = 4,
    InUse = 5,
    /// Stateful analysis requires a host-reported output-presentation delay.
    OutputLatencyUnavailable = 6,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct SpectrumViewSnapshot {
    pub status: SpectrumViewStatus,
    pub analysis_mode: AnalysisViewMode,
    pub channel_mode: SpectrumChannelMode,
    pub channels: u8,
    pub difference: Option<SpectrumDifference>,
    pub spectrum_timeline: crate::SpectrumDifferenceTimeline,
    /// Local POST facts remain available when no PRE is selected or the exact pair is warming.
    /// They never substitute for `difference`, whose presence still proves an exact PRE/POST join.
    pub post_spectrum: Option<SpectrumFrame>,
    pub post_spectrum_history: SpectrumHistory,
    pub perceptual_difference: Option<PerceptualDifference>,
    pub perceptual_timeline: PerceptualDifferenceTimeline,
    pub absolute_timeline: AbsoluteTimeline,
    pub analysis_owner_names: [String; crate::ANALYSIS_SLOT_COUNT],
    pub analysis_occupied_slots: u8,
}

#[derive(Clone, Debug, Default)]
pub struct AttackPairViewSnapshot {
    pub status: SpectrumViewStatus,
    pub pre: Option<AttackHistory>,
    pub post: Option<AttackHistory>,
    pub pair_events: Vec<AttackPairEvent>,
    /// POST measured at each matched PRE onset over that PRE detail's windows (B-1016), so a
    /// paired difference always compares the same content samples.
    pub post_anchored: Vec<crate::AttackDetailedEvent>,
    /// The band POST asked for (B-1096), whether PRE's side of it is there, and PRE's hits in it
    /// as its snapshot declared them (B-1098). POST's own results are read from its runtime
    /// when polled, so this view never holds a band measurement twice.
    pub band: Option<AttackBand>,
    pub pre_band: AttackPreBand,
    pub pre_band_results: Option<Arc<AttackBandResults>>,
}

#[derive(Clone, Copy)]
struct PostSpectrumReceipt {
    read_started_at: Instant,
    window: Option<PostSpectrumWindow>,
}
#[derive(Clone, Copy)]
struct PostSpectrumWindow {
    identity: SnapshotIdentity,
    clock_revision: u64,
    end_samples: i64,
    written_at: Instant,
    valid: bool,
}
#[derive(Clone)]
struct PostSession {
    request_id: Uuid,
    authority_revision: u64,
    attack_origin: Option<AttackPairAuthority>,
    target: Option<SpectrumTarget>,
    last_renewed: Option<Instant>,
    last_renewal_attempt: Option<Instant>,
    started_at: Option<Instant>,
    last_presented_at: Option<Instant>,
    last_presented_end_samples: Option<i64>,
    post_spectrum_receipt: Option<PostSpectrumReceipt>,
    spectrum_pair_clock_seen: bool,
    perceptual_clock_wait: Option<(Uuid, Instant)>,
    spectrum_wrap: Option<joining::SidesSincePresented>,
    spectrum_first_lap: Option<joining::FirstLap>,
    analysis_mode: AnalysisViewMode,
    channel_mode: SpectrumChannelMode,
    spectrum_scope: SpectrumScope,
    state_epoch_samples: Option<i64>,
}
#[derive(Clone)]
struct PreSession {
    request_id: Uuid,
    last_written_end: Option<i64>,
    last_write_attempt_end: Option<i64>,
    last_write_attempt_at: Option<Instant>,
    last_ready_written_at: Option<Instant>,
    instance_dir: PathBuf,
    state_epoch_samples: Option<i64>,
    /// Clock rearm can only end when POST supplies a new request ID.
    awaiting_rearm: bool,
}
pub struct SpectrumCoordinator {
    #[cfg(test)]
    test_clock: Mutex<Option<Arc<clock::TestClock>>>,
    sample_rate: u32,
    runtime: Arc<SpectrumRuntime>,
    attack_runtime: Option<Arc<AttackRuntime>>,
    // Odd generations are visible. Each open/close invalidates old control work.
    post_visibility: AtomicU64,
    /// The DRUM band POST shows, 0 for none, and the band the request last carried to PRE: a
    /// difference renews the request at once.
    post_attack_band: AtomicU8,
    sent_attack_band: AtomicU8,
    /// When the band the request carries last changed: how long PRE has had to declare it.
    attack_band_sent_at: Mutex<Option<Instant>>,
    post_session: Mutex<Option<PostSession>>,
    pre_session: Mutex<Option<PreSession>>,
    pre_request_read_revision: AtomicU64,
    pre_spectrum_publication: Mutex<Option<((u64, u64), SpectrumLapOrigin)>>,
    post_spectrum_clock_revision: AtomicU64,
    // Published under the view lock: clock revision, stream generation, and exact pair.
    post_stateful_publication: [AtomicU64; 3],
    view: Mutex<SpectrumViewSnapshot>,
    mid_side_view: Mutex<mid_side::MidSideSpectrumViewSnapshot>,
    mid_side_presentation: Mutex<mid_side::MidSidePresentation>,
    attack_view: Mutex<AttackPairViewSnapshot>,
    pub(crate) pair_authority_revision: AtomicU64,
    attack_observation_view: Mutex<AttackObservationView>,
    attack_pair_authority: Mutex<Option<AttackPairAuthority>>,
    analysis_lease: Mutex<AnalysisLease>,
    pub(crate) exchange_worker: SpectrumExchangeWorker,
}

impl SpectrumCoordinator {
    pub fn new(sample_rate: u32, runtime: Arc<SpectrumRuntime>) -> Arc<Self> {
        #[cfg(not(test))]
        {
            Self::new_with_lease(sample_rate, runtime, AnalysisLease::for_current_process())
        }
        #[cfg(test)]
        {
            Self::new_for_test(sample_rate, runtime)
        }
    }

    pub fn new_with_attack(
        sample_rate: u32,
        runtime: Arc<SpectrumRuntime>,
        attack_runtime: Option<Arc<AttackRuntime>>,
    ) -> Arc<Self> {
        #[cfg(not(test))]
        {
            Self::new_with_lease_and_attack(
                sample_rate,
                runtime,
                attack_runtime,
                AnalysisLease::for_current_process(),
            )
        }
        #[cfg(test)]
        {
            Self::new_with_lease_and_attack(
                sample_rate,
                runtime,
                attack_runtime,
                AnalysisLease::at_path(
                    crate::PlatformPaths::current_kirin_tmp_root()
                        .join("analysis-tests")
                        .join(format!("{}.lease", Uuid::new_v4())),
                ),
            )
        }
    }
    fn new_with_lease(
        sample_rate: u32,
        runtime: Arc<SpectrumRuntime>,
        analysis_lease: AnalysisLease,
    ) -> Arc<Self> {
        Self::new_with_lease_and_attack(sample_rate, runtime, None, analysis_lease)
    }

    fn new_with_lease_and_attack(
        sample_rate: u32,
        runtime: Arc<SpectrumRuntime>,
        attack_runtime: Option<Arc<AttackRuntime>>,
        analysis_lease: AnalysisLease,
    ) -> Arc<Self> {
        Arc::new(Self {
            #[cfg(test)]
            test_clock: Mutex::new(None),
            sample_rate,
            runtime,
            attack_runtime,
            post_visibility: AtomicU64::new(0),
            post_attack_band: AtomicU8::new(0),
            sent_attack_band: AtomicU8::new(0),
            attack_band_sent_at: Mutex::new(None),
            post_session: Mutex::new(None),
            pre_session: Mutex::new(None),
            pre_request_read_revision: AtomicU64::new(0),
            pre_spectrum_publication: Mutex::new(None),
            post_spectrum_clock_revision: AtomicU64::new(0),
            post_stateful_publication: std::array::from_fn(|_| AtomicU64::new(0)),
            view: Mutex::new(SpectrumViewSnapshot::default()),
            mid_side_view: Mutex::new(Default::default()),
            mid_side_presentation: Mutex::new(Default::default()),
            attack_view: Mutex::new(AttackPairViewSnapshot::default()),
            pair_authority_revision: AtomicU64::new(1),
            attack_observation_view: Mutex::new(AttackObservationView::default()),
            attack_pair_authority: Mutex::new(None),
            analysis_lease: Mutex::new(analysis_lease),
            exchange_worker: SpectrumExchangeWorker::new(),
        })
    }

    #[cfg(test)]
    fn new_for_test(sample_rate: u32, runtime: Arc<SpectrumRuntime>) -> Arc<Self> {
        Self::new_with_lease_and_attack(
            sample_rate,
            runtime,
            None,
            AnalysisLease::at_path(
                crate::PlatformPaths::current_kirin_tmp_root()
                    .join("analysis-tests")
                    .join(format!("{}.lease", Uuid::new_v4())),
            ),
        )
    }

    pub fn post_visible(&self) -> bool {
        self.visible_post_generation().is_some()
    }

    fn visible_post_generation(&self) -> Option<u64> {
        let generation = self.post_visibility.load(Ordering::Acquire);
        (generation & 1 != 0).then_some(generation)
    }

    // Caller holds post_session. The generation and visibility are one publication.
    fn update_post_visibility(&self, visible: bool) -> bool {
        let previous = self.post_visible();
        if previous != visible {
            self.post_visibility.fetch_add(1, Ordering::AcqRel);
        }
        previous
    }

    pub(crate) fn has_valid_pre_request(&self, pre_instance_id: &str, instance_dir: &Path) -> bool {
        validated_request(
            instance_dir,
            pre_instance_id,
            self.sample_rate,
            self.clock_unix_ms(),
        )
        .is_some()
    }

    #[cfg(test)]
    fn ensure_analysis_lease(&self, owner_name: &str) -> std::io::Result<bool> {
        match self.analysis_lease.lock() {
            Ok(mut lease) => lease.try_acquire_for(owner_name),
            Err(poisoned) => poisoned.into_inner().try_acquire_for(owner_name),
        }
    }

    // The worker never takes post_session while it owns the lease lock; Close owns it until the runtime is disabled and the lease released.
    // A late acquisition can therefore release only its own retired generation.
    fn admit_visible_analysis_lease(
        &self,
        generation: u64,
        owner_name: &str,
    ) -> std::io::Result<Option<bool>> {
        let mut lease = self
            .analysis_lease
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        if self.visible_post_generation() != Some(generation) {
            return Ok(None);
        }
        let result = lease.try_acquire_for(owner_name);
        if self.visible_post_generation() != Some(generation) {
            lease.release();
            return Ok(None);
        }
        result.map(Some)
    }

    fn observed_analysis_slots(&self) -> ([String; crate::ANALYSIS_SLOT_COUNT], u8) {
        let lease = self
            .analysis_lease
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        (
            lease.observed_owner_names(),
            lease.observed_occupied_slots(),
        )
    }

    fn release_analysis_lease(&self) {
        let mut lease = match self.analysis_lease.lock() {
            Ok(lease) => lease,
            Err(poisoned) => poisoned.into_inner(),
        };
        lease.release();
    }
}

fn snapshot_path(instance_dir: &Path) -> PathBuf {
    instance_dir.join("spectrum").join("pre.bin")
}

fn perceptual_snapshot_path(instance_dir: &Path) -> PathBuf {
    instance_dir.join("spectrum").join("pre_perceptual.bin")
}

fn attack_snapshot_path(instance_dir: &Path) -> PathBuf {
    instance_dir.join("attack").join("pre.bin")
}

fn renew_request(
    session: &PostSession,
    post_instance_id: &str,
    target: &SpectrumTarget,
    sample_rate: u32,
    now_unix_ms: i64,
    attack_band: Option<AttackBand>,
) -> std::io::Result<()> {
    write_request(
        &target.instance_dir,
        &AnalysisRequest {
            schema: REQUEST_SCHEMA.to_string(),
            request_id: session.request_id.to_string(),
            requested_by_post_instance_id: post_instance_id.to_string(),
            target_pre_instance_id: target.pre_instance_id.clone(),
            sample_rate,
            analysis_mode: session.analysis_mode as u8,
            channel_mode: session.channel_mode as u8,
            spectrum_scope: session.spectrum_scope as u8,
            state_epoch_samples: session.state_epoch_samples,
            expires_at_unix_ms: now_unix_ms.saturating_add(REQUEST_LEASE_MS),
            attack_band: attack_band.map(AttackBand::index),
        },
    )
}

fn cleanup_owned_request(_target: Option<&SpectrumTarget>, _request_id: Uuid) {
    // Shared slots cannot be unlinked conditionally by owner: read-then-remove can delete
    // a successor published between those calls. Retired request/ready leases expire under
    // the existing 1.5 s bound; exact-ID readers reject their snapshots. Atomic publication
    // replaces them. Never remove a current successor or hold a session lock over I/O.
}

fn unix_ms_now() -> i64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .ok()
        .and_then(|duration| i64::try_from(duration.as_millis()).ok())
        .unwrap_or(0)
}

#[cfg(test)]
#[path = "spectrum_exchange_aax_clock_tests.rs"]
mod aax_clock_tests;
#[cfg(test)]
#[path = "attack_exchange_integration_tests.rs"]
mod attack_integration_tests;
#[cfg(all(test, target_os = "macos"))]
#[path = "spectrum_exchange_capacity_bench.rs"]
mod capacity_bench;
#[cfg(test)]
#[path = "spectrum_exchange_integration_tests.rs"]
mod integration_tests;
#[cfg(test)]
#[path = "spectrum_exchange_lease_tests.rs"]
mod lease_tests;
#[cfg(all(test, not(windows)))]
#[path = "spectrum_exchange_lock_tests.rs"]
mod lock_tests;
#[cfg(test)]
#[path = "spectrum_exchange_mid_side_tests.rs"]
mod mid_side_tests;
#[cfg(test)]
#[path = "spectrum_exchange_owner_tests.rs"]
mod owner_tests;
#[cfg(test)]
#[path = "spectrum_exchange_recovery_tests.rs"]
mod recovery_tests;
#[cfg(test)]
#[path = "spectrum_exchange_tests.rs"]
mod tests;
#[cfg(test)]
#[path = "spectrum_exchange_view_tests.rs"]
mod view_tests;
#[cfg(test)]
#[path = "spectrum_exchange_watch_capacity_tests.rs"]
mod watch_capacity_tests;

#[cfg(test)]
#[path = "spectrum_exchange_scope_tests.rs"]
mod scope_tests;

#[cfg(test)]
#[path = "spectrum_exchange_clock_tests.rs"]
mod clock_tests;

#[path = "spectrum_exchange_clock.rs"]
mod clock;

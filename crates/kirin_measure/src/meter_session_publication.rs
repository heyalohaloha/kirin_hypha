//! Shared completed meter snapshot for UI and an independent, best-effort Watch projection.

use super::{MeterSessionSnapshot, MeterSessionState};
use crate::channel_layout::ChannelRole;
use crate::watch_link::WatchLevels;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, RwLock, TryLockError};
use std::time::{Duration, Instant};

#[path = "space_tap.rs"]
pub(crate) mod space_tap;

/// The legacy UI/core publication is independent of the optional Watch display shelf.
pub struct MeterSessionPublication {
    latest: RwLock<(MeterSessionSnapshot, Instant)>,
    watch: Mutex<WatchShelf>,
    watch_discontinuous: AtomicBool,
    /// Stereo samples for the SPACE figure, kept only while it is asked for.
    pub(crate) space: space_tap::SpaceTap,
}

/// An ACTIVE meter that has not advanced for this long is not LIVE.
pub const METER_STALL_AFTER: Duration = Duration::from_secs(1);

#[derive(Clone, Copy)]
pub(crate) struct WatchObservation {
    pub(crate) levels: WatchLevels,
    pub(crate) facts: WatchLevelFacts,
    pub(crate) measured_at: Instant,
    pub(crate) generation: u64,
    pub(crate) measurement_epoch: u64,
    pub(crate) frames: u64,
}

/// The LEVEL page's own current values, captured with the admitted observation.
#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct WatchProgram {
    pub(crate) lufs_m: Option<f64>,
    pub(crate) lufs_s: Option<f64>,
    pub(crate) true_peak: Option<f64>,
    pub(crate) crest: Option<f64>,
    pub(crate) psr: Option<f64>,
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub(crate) struct WatchLevelFacts {
    /// Mono and stereo only; 5.1 keeps its own smaller set.
    pub(crate) program: Option<WatchProgram>,
    pub(crate) surround_5_1: Option<WatchSurround51>,
}

/// Optional Watch facts captured together with the admitted meter observation.
#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct WatchSurround51 {
    pub(crate) peak_dbfs: [Option<f64>; 6],
    pub(crate) clip_events: [Option<u64>; 6],
    pub(crate) lufs_m: Option<f64>,
    pub(crate) lufs_s: Option<f64>,
}

impl WatchSurround51 {
    pub(crate) fn from_roles(
        roles: &[ChannelRole],
        peak: &[Option<f64>],
        clips: &[u64],
        measured: bool,
        lufs_m: Option<f64>,
        lufs_s: Option<f64>,
    ) -> Option<Self> {
        use ChannelRole::{Centre, Left, LeftSurround, Lfe, Right, RightSurround};
        let canonical = [Left, Right, Centre, Lfe, LeftSurround, RightSurround];
        if roles.len() != canonical.len() {
            return None;
        }
        let mut result = Self {
            peak_dbfs: [None; 6],
            clip_events: [None; 6],
            lufs_m: lufs_m.filter(|v| measured && v.is_finite()),
            lufs_s: lufs_s.filter(|v| measured && v.is_finite()),
        };
        for (out, role) in canonical.iter().enumerate() {
            // Reorder only a complete, unambiguous host role map.
            let mut indices = roles.iter().enumerate().filter(|(_, r)| *r == role);
            let (input, _) = indices.next()?;
            if indices.next().is_some() {
                return None;
            }
            if measured {
                result.peak_dbfs[out] =
                    peak.get(input).copied().flatten().filter(|v| v.is_finite());
                result.clip_events[out] = clips.get(input).copied();
            }
        }
        Some(result)
    }
}

// Keep the hot-path observation inline; the small control cases never allocate.
#[allow(clippy::large_enum_variant)]
pub(crate) enum WatchRead {
    Known(WatchObservation),
    Busy,
    Unknown,
}

#[allow(clippy::large_enum_variant)]
pub(crate) enum WatchMixRead {
    Known(Option<MeterSessionSnapshot>),
    Busy,
    Ahead,
    Retired,
}

#[derive(Default)]
struct WatchShelf {
    generation: Option<u64>,
    observed: u64,
    active: u64,
    realtime_since: Option<u64>,
    completed: Option<WatchObservation>,
}

#[derive(Clone, Copy)]
struct WatchFacts {
    generation: u64,
    measurement_epoch: u64,
    observed: u64,
    active: u64,
    rate: u32,
    state: MeterSessionState,
    levels: WatchLevels,
    level: WatchLevelFacts,
}

impl From<&MeterSessionSnapshot> for WatchLevelFacts {
    fn from(snapshot: &MeterSessionSnapshot) -> Self {
        let now = &snapshot.current;
        let read = |value: Option<f64>| value.filter(|v| v.is_finite());
        Self {
            program: (now.computed && matches!(snapshot.stereo.channels, 1 | 2)).then(|| {
                WatchProgram {
                    lufs_m: read(now.lufs_m),
                    lufs_s: read(now.lufs_s),
                    true_peak: read(now.true_peak),
                    crest: read(now.crest),
                    psr: read(now.psr),
                }
            }),
            surround_5_1: WatchSurround51::from_roles(
                snapshot.layout.roles(),
                &snapshot.stereo.sample_peak_dbfs,
                &snapshot.stereo.clip_events,
                now.computed && usize::from(snapshot.stereo.channels) == 6,
                now.lufs_m,
                now.lufs_s,
            ),
        }
    }
}

impl From<&MeterSessionSnapshot> for WatchFacts {
    fn from(snapshot: &MeterSessionSnapshot) -> Self {
        Self {
            generation: snapshot.generation,
            measurement_epoch: snapshot.measurement_epoch,
            observed: snapshot.observed_frames,
            active: snapshot.active_frames,
            rate: snapshot.sample_rate,
            state: snapshot.state,
            levels: snapshot.stereo.vu_dbfs,
            level: WatchLevelFacts::from(snapshot),
        }
    }
}

impl WatchShelf {
    fn update(
        &mut self,
        facts: WatchFacts,
        now: Instant,
        realtime: Option<bool>,
        discontinuity: bool,
    ) {
        let same_generation = self.generation == Some(facts.generation);
        let new_observation = !same_generation || self.observed != facts.observed;
        if !same_generation || discontinuity {
            self.realtime_since = None;
            self.completed = None;
        }
        if facts.state != MeterSessionState::Active || realtime == Some(false) {
            self.realtime_since = None;
            self.completed = None;
        } else if realtime == Some(true) {
            let start = *self
                .realtime_since
                .get_or_insert(if same_generation && !discontinuity {
                    self.active
                } else if self.generation.is_none() {
                    0
                } else {
                    facts.active // prove a full new window after a skipped/transition publication
                });
            let window = ((u64::from(facts.rate) + 5) / 10).saturating_mul(3);
            if new_observation && window != 0 && facts.observed.saturating_sub(start) >= window {
                self.completed = Some(WatchObservation {
                    levels: facts.levels,
                    facts: facts.level,
                    measured_at: now,
                    generation: facts.generation,
                    measurement_epoch: facts.measurement_epoch,
                    frames: facts.observed,
                });
            }
        } else if new_observation {
            self.realtime_since = None;
            self.completed = None;
        }
        self.generation = Some(facts.generation);
        self.observed = facts.observed;
        self.active = facts.active;
    }
}

impl MeterSessionPublication {
    pub fn new(initial: MeterSessionSnapshot) -> Self {
        Self {
            latest: RwLock::new((initial, Instant::now())),
            watch: Mutex::default(),
            watch_discontinuous: AtomicBool::new(false),
            space: Default::default(),
        }
    }

    pub fn publish(&self, snapshot: MeterSessionSnapshot) {
        self.publish_at(snapshot, Instant::now());
    }

    pub(crate) fn publish_at(&self, snapshot: MeterSessionSnapshot, now: Instant) {
        self.publish_observation(snapshot, now, None);
    }

    pub(crate) fn publish_meter_feed(&self, snapshot: MeterSessionSnapshot, watch_realtime: bool) {
        self.publish_observation(snapshot, Instant::now(), Some(watch_realtime));
    }

    fn publish_observation(
        &self,
        snapshot: MeterSessionSnapshot,
        now: Instant,
        realtime: Option<bool>,
    ) {
        let facts = WatchFacts::from(&snapshot);
        if facts.state != MeterSessionState::Active || realtime == Some(false) {
            self.watch_discontinuous.store(true, Ordering::Release);
        }
        let retain_on_contention = {
            // Preserve the old core write and release it before any optional Watch work.
            let mut latest = self
                .latest
                .write()
                .unwrap_or_else(|poisoned| poisoned.into_inner());
            // Accepted-but-not-yet-observed PCM is not a fresh meter receipt.
            let advanced = snapshot.observed_frames != latest.0.observed_frames
                || snapshot.state != latest.0.state
                || snapshot.generation != latest.0.generation;
            if snapshot.generation != latest.0.generation {
                self.watch_discontinuous.store(true, Ordering::Release);
            }
            let progressed_at = if advanced { now } else { latest.1 };
            let retain_on_contention = realtime == Some(true)
                && facts.state == MeterSessionState::Active
                && latest.0.state == MeterSessionState::Active
                && facts.generation == latest.0.generation
                && snapshot.measurement_epoch == latest.0.measurement_epoch
                && facts.rate == latest.0.sample_rate
                && facts.active >= latest.0.active_frames
                && facts.observed >= latest.0.observed_frames;
            *latest = (snapshot, progressed_at);
            retain_on_contention
        };
        // A dropped optional delivery is not a break in known same-generation realtime.
        // Do not refresh the completed shelf or clear a previously recorded break here.
        match self.watch.try_lock() {
            Ok(mut watch) => {
                let discontinuity = self.watch_discontinuous.swap(false, Ordering::AcqRel);
                watch.update(facts, now, realtime, discontinuity);
            }
            Err(TryLockError::WouldBlock) if retain_on_contention => {}
            Err(_) => self.watch_discontinuous.store(true, Ordering::Release),
        }
    }

    pub fn try_snapshot(&self) -> Option<MeterSessionSnapshot> {
        match self.latest.try_read() {
            Ok(latest) => Some(latest.0.clone()),
            Err(TryLockError::Poisoned(poisoned)) => Some(poisoned.into_inner().0.clone()),
            Err(TryLockError::WouldBlock) => None,
        }
    }

    /// A current match is required for every optional Watch output. Only the 5 Hz
    /// projection tick copies the data; conversion and serialization never hold this lock.
    pub(crate) fn try_watch_mix_snapshot(
        &self,
        observation: WatchObservation,
        copy: bool,
    ) -> Option<Option<MeterSessionSnapshot>> {
        match self.watch_mix_snapshot(observation, copy) {
            WatchMixRead::Known(value) => Some(value),
            WatchMixRead::Busy | WatchMixRead::Ahead | WatchMixRead::Retired => None,
        }
    }

    pub(crate) fn watch_mix_snapshot(
        &self,
        observation: WatchObservation,
        copy: bool,
    ) -> WatchMixRead {
        if self.watch_discontinuous.load(Ordering::Acquire) {
            return WatchMixRead::Retired;
        }
        let latest = match self.latest.try_read() {
            Ok(latest) => latest,
            Err(TryLockError::WouldBlock) => {
                return if self.watch_discontinuous.load(Ordering::Acquire) {
                    WatchMixRead::Retired
                } else {
                    WatchMixRead::Busy
                };
            }
            Err(TryLockError::Poisoned(_)) => return WatchMixRead::Retired,
        };
        let snapshot = &latest.0;
        if self.watch_discontinuous.load(Ordering::Acquire)
            || snapshot.state != MeterSessionState::Active
            || !snapshot.current.computed
            || snapshot.generation != observation.generation
            || snapshot.measurement_epoch != observation.measurement_epoch
            || snapshot.observed_frames < observation.frames
            || !snapshot
                .stereo
                .vu_dbfs
                .iter()
                .flatten()
                .any(|v| v.is_finite())
        {
            return WatchMixRead::Retired;
        }
        if snapshot.observed_frames > observation.frames {
            return WatchMixRead::Ahead;
        }
        WatchMixRead::Known(copy.then(|| snapshot.clone()))
    }

    pub(crate) fn try_watch_observation(&self) -> WatchRead {
        if self.watch_discontinuous.load(Ordering::Acquire) {
            return WatchRead::Unknown;
        }
        let row = match self.watch.try_lock() {
            Ok(row) => row,
            Err(TryLockError::WouldBlock) => {
                return if self.watch_discontinuous.load(Ordering::Acquire) {
                    WatchRead::Unknown
                } else {
                    WatchRead::Busy
                };
            }
            Err(TryLockError::Poisoned(_)) => return WatchRead::Unknown,
        };
        if self.watch_discontinuous.load(Ordering::Acquire) {
            return WatchRead::Unknown;
        }
        row.completed.map_or(WatchRead::Unknown, WatchRead::Known)
    }

    #[cfg(test)]
    pub(crate) fn while_watch_busy_for_test<T>(&self, test: impl FnOnce() -> T) -> T {
        let _held = self.watch.lock().unwrap();
        test()
    }

    #[cfg(test)]
    pub(crate) fn while_busy_for_test<T>(&self, test: impl FnOnce() -> T) -> T {
        let _held = self.latest.write().unwrap();
        test()
    }

    /// The published meter is ACTIVE but has not advanced for [`METER_STALL_AFTER`]. A busy
    /// publication is not evidence of a stall.
    pub fn stalled_at(&self, now: Instant) -> bool {
        self.latest.try_read().is_ok_and(|latest| {
            latest.0.state == MeterSessionState::Active
                && now.saturating_duration_since(latest.1) >= METER_STALL_AFTER
        })
    }
}

#[cfg(test)]
#[path = "meter_session_publication_tests.rs"]
mod tests;

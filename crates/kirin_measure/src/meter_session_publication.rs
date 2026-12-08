//! Shared completed meter snapshot for UI and an independent, best-effort Watch projection.

use super::{MeterSessionSnapshot, MeterSessionState};
use crate::channel_layout::ChannelRole;
use crate::watch_link::WatchLevels;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, RwLock, TryLockError};
use std::time::{Duration, Instant};

/// The legacy UI/core publication is independent of the optional Watch display shelf.
pub struct MeterSessionPublication {
    latest: RwLock<(MeterSessionSnapshot, Instant)>,
    watch: Mutex<WatchShelf>,
    watch_discontinuous: AtomicBool,
}

/// An ACTIVE meter that has not advanced for this long is not LIVE.
pub const METER_STALL_AFTER: Duration = Duration::from_secs(1);

#[derive(Clone, Copy)]
pub(crate) struct WatchObservation {
    pub(crate) levels: WatchLevels,
    pub(crate) surround_5_1: Option<WatchSurround51>,
    pub(crate) measured_at: Instant,
    pub(crate) generation: u64,
    pub(crate) measurement_epoch: u64,
    pub(crate) frames: u64,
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
    surround_5_1: Option<WatchSurround51>,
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
            surround_5_1: WatchSurround51::from_roles(
                snapshot.layout.roles(),
                &snapshot.stereo.sample_peak_dbfs,
                &snapshot.stereo.clip_events,
                snapshot.current.computed && usize::from(snapshot.stereo.channels) == 6,
                snapshot.current.lufs_m,
                snapshot.current.lufs_s,
            ),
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
                    surround_5_1: facts.surround_5_1,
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
            let advanced = snapshot.active_frames != latest.0.active_frames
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
        let latest = self.latest.try_read().ok()?;
        let snapshot = &latest.0;
        if self.watch_discontinuous.load(Ordering::Acquire)
            || snapshot.state != MeterSessionState::Active
            || !snapshot.current.computed
            || snapshot.generation != observation.generation
            || snapshot.measurement_epoch != observation.measurement_epoch
            || snapshot.observed_frames != observation.frames
            || !snapshot
                .stereo
                .vu_dbfs
                .iter()
                .flatten()
                .any(|v| v.is_finite())
        {
            return None;
        }
        Some(copy.then(|| snapshot.clone()))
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
mod tests {
    use super::*;
    use crate::{channel_layout::ChannelLayout, meter_session::MeterSession};

    #[test]
    fn watch_wire_uses_completed_monotonic_observation_not_watch_tick() {
        let cursor = Instant::now();
        let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
        let source = MeterSessionPublication::new(meter.snapshot());
        let hundred_ms = vec![0.25; 4800];
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
        for i in 0..3 {
            assert!(meter.push_active(&hundred_ms));
            source.publish_observation(
                meter.snapshot(),
                cursor + Duration::from_millis(i),
                Some(true),
            );
        }
        let WatchRead::Known(finished) = source.try_watch_observation() else {
            panic!("completed sample absent")
        };
        assert_eq!(finished.measured_at, cursor + Duration::from_millis(2));
        assert_eq!(finished.levels, meter.snapshot().stereo.vu_dbfs);
        assert!(finished.levels[0].is_some());
        source.publish_observation(meter.snapshot(), cursor + Duration::from_millis(500), None);
        let WatchRead::Known(repeated) = source.try_watch_observation() else {
            panic!("unmodified sample lost")
        };
        assert_eq!(repeated.measured_at, finished.measured_at);
        meter.pause();
        source.publish_observation(meter.snapshot(), cursor, None);
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    }

    #[test]
    fn watch_wire_offline_and_unknown_require_a_whole_fresh_live_window() {
        let cursor = Instant::now();
        let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
        let source = MeterSessionPublication::new(meter.snapshot());
        let span = vec![0.25; 4_800];
        for _ in 0..4 {
            assert!(meter.push_active(&span));
            source.publish_observation(meter.snapshot(), cursor, Some(false));
        }
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
        assert!(
            meter.snapshot().stereo.vu_dbfs[0].is_some(),
            "legacy meter advances offline"
        );
        for _ in 0..2 {
            assert!(meter.push_active(&span));
            source.publish_observation(meter.snapshot(), cursor, Some(true));
            assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
        }
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(true));
        assert!(matches!(
            source.try_watch_observation(),
            WatchRead::Known(_)
        ));
        source.publish_observation(meter.snapshot(), cursor, Some(false));
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    }

    #[test]
    fn contended_shelf_does_not_block_legacy_publication_or_resurface_stale_fact() {
        let cursor = Instant::now();
        let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
        let source = MeterSessionPublication::new(meter.snapshot());
        let span = vec![0.25; 4_800];
        for _ in 0..3 {
            assert!(meter.push_active(&span));
            source.publish_observation(meter.snapshot(), cursor, Some(true));
        }
        assert!(matches!(
            source.try_watch_observation(),
            WatchRead::Known(_)
        ));
        source.while_watch_busy_for_test(|| {
            assert!(matches!(source.try_watch_observation(), WatchRead::Busy));
            assert!(meter.push_active(&span));
            source.publish_observation(meter.snapshot(), cursor, Some(false));
            assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
            assert_eq!(source.try_snapshot().unwrap().active_frames, 19_200);
        });
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
        for _ in 0..3 {
            assert!(meter.push_active(&span));
            source.publish_observation(meter.snapshot(), cursor, Some(true));
            assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
        }
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(true));
        assert!(matches!(
            source.try_watch_observation(),
            WatchRead::Known(_)
        ));
    }

    #[test]
    fn same_generation_realtime_contention_preserves_original_observation() {
        let clock = Instant::now();
        let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
        let source = MeterSessionPublication::new(meter.snapshot());
        let samples = vec![0.25; 4_800];
        for _ in 0..3 {
            assert!(meter.push_active(&samples));
            source.publish_observation(meter.snapshot(), clock, Some(true));
        }
        let WatchRead::Known(original) = source.try_watch_observation() else {
            panic!("no completed source window");
        };
        assert!(meter.push_active(&samples));
        let advanced = meter.snapshot();
        for _ in 0..10_000 {
            source.while_watch_busy_for_test(|| {
                source.publish_observation(
                    advanced.clone(),
                    clock + Duration::from_millis(500),
                    Some(true),
                );
                assert!(matches!(source.try_watch_observation(), WatchRead::Busy));
            });
            let WatchRead::Known(retained) = source.try_watch_observation() else {
                panic!("known realtime shelf retired on contention");
            };
            assert_eq!(
                (
                    retained.generation,
                    retained.frames,
                    retained.measured_at,
                    retained.levels
                ),
                (original.generation, original.frames, clock, original.levels)
            );
        }
        source.publish_observation(advanced, clock + Duration::from_millis(600), Some(true));
        let WatchRead::Known(resumed) = source.try_watch_observation() else {
            panic!("contention unnecessarily restarted the realtime window");
        };
        assert!(resumed.frames > original.frames);
        assert_eq!(resumed.measured_at, clock + Duration::from_millis(600));
    }

    #[test]
    fn true_discontinuities_still_retire_under_contention() {
        let clock = Instant::now();
        let samples = vec![0.25; 4_800];
        for case in ["offline", "paused", "new_generation", "source_unknown"] {
            let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
            let source = MeterSessionPublication::new(meter.snapshot());
            for _ in 0..3 {
                assert!(meter.push_active(&samples));
                source.publish_observation(meter.snapshot(), clock, Some(true));
            }
            assert!(matches!(
                source.try_watch_observation(),
                WatchRead::Known(_)
            ));
            assert!(meter.push_active(&samples));
            let mut changed = meter.snapshot();
            let realtime = match case {
                "offline" => Some(false),
                "paused" => {
                    changed.state = MeterSessionState::Paused;
                    Some(true)
                }
                "new_generation" => {
                    changed.generation += 1;
                    Some(true)
                }
                _ => None,
            };
            let later = clock + Duration::from_millis(500);
            source.while_watch_busy_for_test(|| {
                source.publish_observation(changed, later, realtime);
                assert!(
                    matches!(source.try_watch_observation(), WatchRead::Unknown),
                    "{case}"
                );
            });
            assert!(
                matches!(source.try_watch_observation(), WatchRead::Unknown),
                "{case}"
            );
        }
    }
}

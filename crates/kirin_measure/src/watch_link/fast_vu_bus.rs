//! The needle of one instance as the bus thread reads it: the same sample, the same gates and
//! the same 300 ms of grace as the instance's own file, without a file or a thread.
use super::*;
use crate::watch_snapshot_lease::watch_bus::Needle;

/// The last value handed over.
#[derive(Default)]
struct Kept {
    seq: u64,
    source_ns: u64,
    format: u64,
    channels: u64,
}

#[derive(Default)]
struct Memory {
    kept: Option<Kept>,
    state: Option<crate::SignalState>,
    retired: bool,
    ring: FirstNeedleRing,
}

impl Sidecar {
    pub(in super::super) fn source(&self) -> Option<&Arc<dyn NeedleSource>> {
        self.needle.as_ref()
    }

    /// The next route carries this answer to the worker.
    pub(in super::super) fn follow(&mut self, demand: Option<Demand>) {
        self.demand = demand;
    }

    /// The same owner is still there and had nothing to write in this tick.
    pub(in super::super) fn touch(&self, now: Instant) {
        if let Ok(mut route) = self.shared.route.lock() {
            if let Some(route) = route.as_mut() {
                route.checked = now;
            }
        }
    }
}

pub(super) struct BusNeedle {
    shared: Arc<Shared>,
    meta: Arc<WatchMetadata>,
    signal: Arc<crate::SignalStateWord>,
    tracker: Arc<crate::record_take::RecordTakeTracker>,
    audition: Option<Arc<AtomicBool>>,
    pulse: Option<Arc<super::super::WatchPulse>>,
    memory: Mutex<Memory>,
}

impl BusNeedle {
    pub(super) fn new(
        shared: Arc<Shared>,
        meta: Arc<WatchMetadata>,
        signal: Arc<crate::SignalStateWord>,
        tracker: Arc<crate::record_take::RecordTakeTracker>,
        audition: Option<Arc<AtomicBool>>,
        pulse: Option<Arc<super::super::WatchPulse>>,
    ) -> Self {
        Self {
            shared,
            meta,
            signal,
            tracker,
            audition,
            pulse,
            memory: Mutex::default(),
        }
    }

    fn allowed(&self, state: crate::SignalState) -> bool {
        !self.shared.closed.load(SeqCst)
            && self.meta.fast_vu.wanted.load(SeqCst) == self.shared.token
            && safe_mode(
                state,
                self.tracker.watch_block_is_offline(),
                self.meta.blind_barrier.load(SeqCst),
                self.audition.as_ref().is_some_and(|flag| flag.load(SeqCst)),
            )
    }

    fn ring(&self) {
        if let Some(pulse) = &self.pulse {
            pulse.state_changed();
        }
    }

    /// A moment's lateness keeps the value until its own sample is 300 ms old.
    fn still_stands(&self, route: &Route, kept: &Kept) -> bool {
        let vu = &self.meta.fast_vu;
        written_belongs_to_binding(kept.seq, route.after_seq)
            && kept.format == route.format
            && kept.channels == vu.channels.load(SeqCst)
            && vu
                .age_of(kept.source_ns)
                .is_some_and(|age| age < hold::HOLD_LIMIT)
    }
}

impl NeedleSource for BusNeedle {
    fn needle(&self, now: Instant, wall: SystemTime) -> Needle {
        let (Ok(mut memory), Ok(route)) = (self.memory.try_lock(), self.shared.route.try_lock())
        else {
            return Needle::Same; // The owner is changing the route. The next lap knows more.
        };
        let vu = &self.meta.fast_vu;
        let state = crate::load_signal_state(&self.signal);
        let Some(route) = route.as_ref() else {
            *memory = Memory::default();
            return Needle::Closed;
        };
        let retired = state == crate::SignalState::Inactive && vu.closed_after(route.after_seq);
        if memory.state != Some(state) || (retired && !memory.retired) {
            self.ring();
        }
        memory.state = Some(state);
        memory.retired = retired;
        if !self.allowed(state)
            || route.format != self.meta.format_scope.load(SeqCst)
            || vu.channels.load(SeqCst) == 0
        {
            memory.kept = None;
            return Needle::Closed;
        }
        let read = || route.fresh(now).then(|| vu.read(route, wall)).flatten();
        let next = read_at_most_twice_after_writer_overlap(|| vu.seq.load(SeqCst), read);
        let Some(wire) = next else {
            if memory
                .kept
                .as_ref()
                .is_some_and(|kept| self.still_stands(route, kept))
            {
                return Needle::Same;
            }
            memory.kept = None;
            return Needle::Closed;
        };
        let first = memory.kept.is_none();
        if memory
            .kept
            .as_ref()
            .is_some_and(|kept| kept.seq == wire.seq && kept.format == route.format)
        {
            return Needle::Same;
        }
        let Some(bytes) = encode_v1_with_optional_batch(&wire) else {
            return Needle::Same;
        };
        memory.kept = Some(Kept {
            seq: wire.seq,
            source_ns: wire.source_ns,
            format: route.format,
            channels: wire.channels as u64,
        });
        if first {
            if memory.ring.due(now) {
                self.ring();
            }
        } else {
            memory.ring = FirstNeedleRing::default();
        }
        Needle::Value(bytes)
    }
}

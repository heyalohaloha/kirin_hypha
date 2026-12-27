//! Measurement worker idle-state predicates.
use super::*;

/// Measure Thread の通常ループ間隔。
pub(super) const LOOP_SLEEP: Duration = Duration::from_millis(100);

/// Record 中の idle poll 間隔。
///
/// Offline bounce は wall-clock より速く Audio Thread が進むため、Record 中だけ短い sleep にして
/// Audio→Measure ring の滞留を減らす。Audio Thread からの通知や lock は増やさない。
pub(super) const RECORD_LOOP_SLEEP: Duration = Duration::from_millis(1);

/// heartbeat が変化しないまま何 tick 経過したら process() 停止と判定するか。
/// 4 tick × 100 ms = 400 ms。2回連続の200 ms監視境界を満たしつつ、一時的なcallback揺れを
/// 1回分吸収する。音声callbackが継続する実際の無音は別のsilence gateが扱うため、ここで
/// 3秒保持するとtransport停止後に古い値と履歴だけが残る。
pub(super) const HEARTBEAT_STALE_TICKS: u32 = 4;
pub(super) const TICK: Duration = LOOP_SLEEP; // 100ms

/// 鮮度の live ウィンドウ = 4 tick × 100ms = 400ms。製品はこの導出値、
/// テストは `LivenessEvaluator::new` に任意 Duration を注入する。
pub fn live_window() -> Duration {
    TICK * HEARTBEAT_STALE_TICKS
}

#[inline]
pub(super) fn idle_sleep_for_record_state(is_recording: bool) -> Duration {
    if is_recording {
        RECORD_LOOP_SLEEP
    } else {
        LOOP_SLEEP
    }
}

/// heartbeat が鮮度切れになった後の表示状態。
///
/// host component が active のままなら通常の処理停止（transport停止・無音・一時停止）なので
/// Inactive。host が component 自体を deactivate した場合だけ Bypassed とする。
#[inline]
pub fn stalled_signal_state(host_component_active: bool) -> SignalState {
    if host_component_active {
        SignalState::Inactive
    } else {
        SignalState::Bypassed
    }
}

// Short host reconfiguration must not be announced as bypass even after callbacks have
// already gone stale. The Audio Thread does not call these host-control/worker methods.
const COMPONENT_OFF_GRACE_NANOS: u64 = 200_000_000;

#[derive(Default)]
pub(super) struct HostComponentClock {
    generation: Option<u64>,
    // Age received from the processor plus time in this engine. No absolute
    // Instant conversion or underflow when OFF predates the engine epoch.
    off: Option<(u64, u64)>,
    max_off_elapsed_nanos: u64,
    published_bypass: bool,
}

impl HostComponentClock {
    fn set(&mut self, active: bool, stamp: Option<(u64, u64, bool)>, now: u64) -> bool {
        if let Some((generation, age, _)) = stamp {
            if generation == 0 || (active && age != 0) {
                return false;
            }
            if let Some(previous) = self.generation {
                if generation < previous || (generation == previous && active != self.off.is_none())
                {
                    return false;
                }
                // A same-generation notification never restarts or lengthens OFF.
                if generation == previous {
                    return true;
                }
            }
            self.generation = Some(generation);
            self.off = (!active).then_some((age, now));
            self.max_off_elapsed_nanos = 0;
        } else {
            // A legacy static caller cannot supersede an established owner stamp.
            if self.generation.is_some() {
                return false;
            }
            if active {
                self.off = None;
                self.max_off_elapsed_nanos = 0;
            } else if self.off.is_none() {
                self.off = Some((0, now));
                self.max_off_elapsed_nanos = 0;
            }
        }
        true
    }

    fn stalled_state(&mut self, now: u64) -> SignalState {
        let Some((age, at)) = self.off else {
            return SignalState::Inactive;
        };
        // A late observation must not move this OFF edge back inside grace.
        self.max_off_elapsed_nanos = self.max_off_elapsed_nanos.max(now);
        stalled_signal_state(
            age.saturating_add(self.max_off_elapsed_nanos.saturating_sub(at))
                < COMPONENT_OFF_GRACE_NANOS,
        )
    }
}

impl LivenessEvaluator {
    fn component_elapsed_nanos(&self) -> u64 {
        self.epoch.elapsed().as_nanos().min(u64::MAX as u128) as u64
    }

    // A fresh engine starts a separate heartbeat grace. Independently proven
    // host OFF may still mature before the first audio callback in that grace.
    pub(super) fn before_first_callback(&self) -> bool {
        self.heartbeat.load(Ordering::Relaxed) == 0
            && self.last_change_nanos.load(Ordering::Relaxed) == 0
    }

    /// Non-RT only. Serialize with the worker so a worker cannot publish an
    /// older host classification after a newer generation has been installed.
    pub fn publish_host_component(
        &self,
        signal_state: &crate::SignalStateWord,
        active: bool,
        stamp: Option<(u64, u64, bool)>,
        injected_clock: impl FnOnce() -> Option<u64>,
    ) {
        self.publish_host_component_before_store(
            signal_state,
            active,
            stamp,
            injected_clock,
            || {},
        );
    }

    fn publish_host_component_before_store(
        &self,
        signal_state: &crate::SignalStateWord,
        active: bool,
        stamp: Option<(u64, u64, bool)>,
        injected_clock: impl FnOnce() -> Option<u64>,
        before_store: impl FnOnce(),
    ) {
        let Ok(mut host) = self.host_component.lock() else {
            return;
        };
        let previous = signal_state.snapshot();
        let now = injected_clock().unwrap_or_else(|| self.component_elapsed_nanos());
        if !host.set(active, stamp, now) {
            return;
        }
        let classified = host.stalled_state(now);
        let heartbeat_at_decision = self.heartbeat.load(Ordering::Relaxed);
        let before_first_callback = self.before_first_callback() && previous >> 2 == 0;
        let fresh_off = before_first_callback
            && stamp.is_some_and(|(_, _, restore)| restore)
            && classified == SignalState::Bypassed;
        // A true edge can also retract our own mature restoration immediately;
        // do not clear an explicit, live Audio Thread bypass.
        let retract_restored = before_first_callback && active && host.published_bypass;
        if fresh_off || retract_restored || !self.is_live_at(now) {
            before_store();
            let written = crate::SignalStateWord::with_classification(previous, classified);
            if !signal_state.set_if_unchanged(previous, written) {
                return; // A newer explicit audio publication, including the same signal value.
            }
            if !self.restore_after_callback(signal_state, heartbeat_at_decision, written, previous)
            {
                host.published_bypass = classified == SignalState::Bypassed;
            }
        }
    }

    #[cfg(test)]
    fn publish_host_component_at(
        &self,
        signal_state: &crate::SignalStateWord,
        active: bool,
        stamp: Option<(u64, u64, bool)>,
        now: u64,
    ) {
        self.publish_host_component(signal_state, active, stamp, || Some(now));
    }

    // Not used by either RT signal-state ABI.
    pub(super) fn publish_stalled_signal_state(
        &self,
        signal_state: &crate::SignalStateWord,
        initial_only: bool,
    ) -> SignalState {
        self.publish_worker_stall(signal_state, initial_only, || None)
    }

    fn publish_worker_stall(
        &self,
        signal_state: &crate::SignalStateWord,
        initial_only: bool,
        injected_clock: impl FnOnce() -> Option<u64>,
    ) -> SignalState {
        self.publish_worker_stall_before_store(signal_state, initial_only, injected_clock, || {})
    }

    fn publish_worker_stall_before_store(
        &self,
        signal_state: &crate::SignalStateWord,
        initial_only: bool,
        injected_clock: impl FnOnce() -> Option<u64>,
        before_store: impl FnOnce(),
    ) -> SignalState {
        let Ok(mut host) = self.host_component.lock() else {
            return load_signal_state(signal_state);
        };
        let previous = signal_state.snapshot();
        let now = injected_clock().unwrap_or_else(|| self.component_elapsed_nanos());
        let state = host.stalled_state(now);
        let heartbeat_at_decision = self.heartbeat.load(Ordering::Relaxed);
        if initial_only {
            if !self.before_first_callback()
                || previous >> 2 != 0
                || crate::SignalStateWord::state_of(previous) != SignalState::Inactive
                || state != SignalState::Bypassed
            {
                return load_signal_state(signal_state);
            }
        } else if self.is_live_at(now) {
            return load_signal_state(signal_state);
        }
        before_store();
        let written = crate::SignalStateWord::with_classification(previous, state);
        if !signal_state.set_if_unchanged(previous, written)
            || self.restore_after_callback(signal_state, heartbeat_at_decision, written, previous)
        {
            return load_signal_state(signal_state);
        }
        host.published_bypass = state == SignalState::Bypassed;
        state
    }

    // Only non-RT publishers use this; the callback and its explicit bypass ABI are unchanged.
    // A callback which completed since classification owns the state we displaced. If the
    // signal has already changed again, never replace that different, newer state.
    fn restore_after_callback(
        &self,
        signal_state: &crate::SignalStateWord,
        heartbeat_at_decision: u32,
        written: u64,
        previous: u64,
    ) -> bool {
        if self.heartbeat.load(Ordering::Acquire) == heartbeat_at_decision {
            return false;
        }
        if previous != written {
            let _ = signal_state.set_if_unchanged(written, previous);
        }
        true
    }

    #[cfg(test)]
    fn publish_worker_stall_at(
        &self,
        signal_state: &crate::SignalStateWord,
        initial_only: bool,
        now: u64,
    ) -> SignalState {
        self.publish_worker_stall(signal_state, initial_only, || Some(now))
    }

    #[cfg(test)]
    pub(super) fn set_host_component_active_at(&self, active: bool, now: u64) {
        self.host_component.lock().unwrap().set(active, None, now);
    }

    #[cfg(test)]
    pub(super) fn stalled_state_at(&self, now: u64) -> SignalState {
        self.host_component.lock().unwrap().stalled_state(now)
    }

    #[cfg(test)]
    pub(super) fn host_component_active(&self) -> bool {
        self.host_component.lock().unwrap().off.is_none()
    }
}

pub(super) fn should_process_phase_d(is_recording: bool) -> bool {
    is_recording
}

/// Queued PCM alone is not progress: its cursor, frame or generation proof may be pending.
pub(super) fn should_continue_measurement(processed_samples: usize, queued_samples: usize) -> bool {
    processed_samples > 0 && queued_samples > 0
}

/// SignalState controls Watch freshness and GUI visibility. Record admission is owned by the
/// Record state machine and capture clock; once Audio Thread has admitted a buffer, silence is
/// still factual audio and must pass through every Record engine. Treating Inactive as a Record
/// boundary resets Phase D and creates sparse 100 ms optional fields on quiet buses.
#[inline]
pub(super) fn should_suspend_measurement(state: SignalState, is_recording: bool) -> bool {
    !is_recording && state != SignalState::Active
}

impl RecordStateMachine {
    /// The end of a measuring lap. While SPACE is asked for, Watch drains twice as often; the
    /// meter is fed the same samples in shorter pieces.
    pub(crate) fn wait_for_watch_work(
        &self,
        is_recording: bool,
        meter: Option<&crate::MeterSessionPublication>,
    ) {
        if is_recording || !meter.is_some_and(|meter| meter.space.wanted()) {
            return self.wait_for_measure_work(is_recording);
        }
        #[cfg(test)]
        worker_probe::idle(is_recording);
        self.note_measure_idle_wait();
        thread::park_timeout(crate::meter_session::space_tap::MEASURE_WAIT);
        self.note_measure_idle_return(is_recording);
    }

    pub(crate) fn wait_for_measure_work(&self, is_recording: bool) {
        #[cfg(test)]
        worker_probe::idle(is_recording);
        self.note_measure_idle_wait();
        if is_recording {
            thread::sleep(idle_sleep_for_record_state(true));
        } else {
            thread::park_timeout(idle_sleep_for_record_state(false));
        }
        self.note_measure_idle_return(is_recording);
    }
}

#[cfg(test)]
#[path = "measure_worker_idle_tests.rs"]
mod tests;

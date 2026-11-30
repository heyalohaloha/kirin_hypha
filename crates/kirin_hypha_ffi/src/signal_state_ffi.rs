//! Signal availability, host activation, and their real-time-safe C ABI.

use std::panic::{catch_unwind, AssertUnwindSafe};

use kirin_measure::{load_signal_state, store_signal_state, SignalState};

use super::KirinHyphaEngine;

#[cfg(test)]
thread_local! {
    static X2_TEST_ELAPSED: std::cell::Cell<Option<u64>> = const { std::cell::Cell::new(None) };
}

/// Map the internal enum to the stable C ABI codes: Inactive=0, Active=1, Bypassed=2.
///
/// This is the exact inverse of `KirinHyphaEngine::set_signal_state` for known codes.
#[inline]
fn signal_state_to_abi(state: SignalState) -> u8 {
    match state {
        SignalState::Inactive => 0,
        SignalState::Active => 1,
        SignalState::Bypassed => 2,
    }
}

impl KirinHyphaEngine {
    /// Set the signal state from the stable C ABI code.
    /// Call only from the Audio Thread: the activity journal has one producer.
    pub fn set_signal_state(&self, abi_state: u8) {
        let state = match abi_state {
            1 => SignalState::Active,
            2 => SignalState::Bypassed,
            _ => SignalState::Inactive,
        };
        self.record_take_tracker
            .note_meter_active(state == SignalState::Active);
        store_signal_state(&self.signal_state, state);
    }

    /// Publish VST3 component activation without treating transient reconfiguration as bypass.
    pub fn set_host_component_active(&self, active: bool) {
        self.publish_host_activation(active, None);
    }

    fn publish_host_activation(&self, active: bool, stamp: Option<(u64, u64, bool)>) {
        self.liveness
            .publish_host_component(&self.signal_state, active, stamp, || {
                #[cfg(test)]
                {
                    X2_TEST_ELAPSED.with(|clock| clock.get())
                }
                #[cfg(not(test))]
                {
                    None
                }
            });
    }

    /// Read the heartbeat-aware signal state using the stable C ABI code.
    pub fn signal_state_abi(&self) -> u8 {
        signal_state_to_abi(load_signal_state(&self.signal_state))
    }
}

/// Set signal state: 0=Inactive, 1=Active, 2=Bypassed.
///
/// # Safety
/// `handle` must be null or a live engine pointer.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_set_signal_state(handle: *mut KirinHyphaEngine, state: u8) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return;
        }
        unsafe { (*handle).set_signal_state(state) };
    }));
}

/// Notify VST3 component activation separately from transport and silence state.
///
/// A short host reconfiguration remains inside the heartbeat grace period. Only sustained
/// deactivation is published as Bypassed by the shared liveness evaluator.
///
/// # Safety
/// `handle` must be null or a live engine pointer.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_set_host_component_active(
    handle: *mut KirinHyphaEngine,
    active: bool,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return;
        }
        unsafe { (*handle).set_host_component_active(active) };
    }));
}

/// Private static-link lifecycle contract. The Processor owns this generation
/// and OFF age across prepare; it is not a persisted or Watch field.
///
/// # Safety
/// Non-RT only. A non-null handle must be live under the Processor's handle lock.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_set_host_component_activation_stamp(
    handle: *mut KirinHyphaEngine,
    active: bool,
    generation: u64,
    off_age_ns: u64,
    restoring: bool,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return;
        }
        unsafe {
            (*handle).publish_host_activation(active, Some((generation, off_age_ns, restoring)))
        };
    }));
}

/// Read signal state: 0=Inactive, 1=Active, 2=Bypassed.
///
/// The measure thread may replace stale Active with Inactive after heartbeat loss, so callers do
/// not retain an obsolete active display after processing stops.
///
/// # Safety
/// `handle` must be null or a live engine pointer.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_get_signal_state(handle: *mut KirinHyphaEngine) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return 0;
        }
        unsafe { (*handle).signal_state_abi() }
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use kirin_measure::SignalState;

    use super::{
        kirin_hypha_get_signal_state, kirin_hypha_set_host_component_active,
        kirin_hypha_set_signal_state, signal_state_to_abi,
    };

    #[test]
    fn signal_state_to_abi_is_inverse_of_the_setter_mapping() {
        assert_eq!(signal_state_to_abi(SignalState::Inactive), 0);
        assert_eq!(signal_state_to_abi(SignalState::Active), 1);
        assert_eq!(signal_state_to_abi(SignalState::Bypassed), 2);
    }

    fn synthetic_engine() -> super::KirinHyphaEngine {
        use crate::channel_abi::ChannelLayout;
        use std::sync::atomic::Ordering;
        let engine = super::KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        // Disable and join only this fixture's owned worker; the virtual clock
        // will be the sole classification producer observed below.
        engine.shutdown.store(true, Ordering::Release);
        engine.watchdog_shutdown.store(true, Ordering::Release);
        let watchdog = engine.watchdog_handle.lock().unwrap().take();
        if let Some(thread) = watchdog {
            thread.join().expect("fixture watchdog joined");
        }
        engine
    }

    #[test]
    fn stale_ffi_off_does_not_announce_bypass_until_continuous() {
        use super::{KirinHyphaEngine, X2_TEST_ELAPSED};
        let mut engine = synthetic_engine();
        let handle = &mut engine as *mut KirinHyphaEngine;
        let off = 1_000_000_000;
        for (elapsed, active, expected) in [
            (0, false, 0),
            (199_999_999, false, 0),
            (200_000_000, false, 2),
            (200_000_001, true, 0),
            (200_000_002, false, 0),
            (200_000_003, true, 0),
            (400_000_002, true, 0),
        ] {
            X2_TEST_ELAPSED.with(|clock| clock.set(Some(off + elapsed)));
            unsafe {
                kirin_hypha_set_host_component_active(handle, active);
                assert_eq!(
                    kirin_hypha_get_signal_state(handle),
                    expected,
                    "ns={elapsed}, active={active}"
                );
            }
        }
        X2_TEST_ELAPSED.with(|clock| clock.set(None));
    }

    #[test]
    fn stamped_first_open_reprepare_recovery_and_late_generation() {
        use super::{kirin_hypha_set_host_component_activation_stamp as stamp, X2_TEST_ELAPSED};
        let mut old = synthetic_engine();
        let mut new = synthetic_engine();
        let mut open = synthetic_engine();
        let mut rebuilt = synthetic_engine();
        X2_TEST_ELAPSED.with(|clock| clock.set(Some(10)));
        unsafe {
            // Restored OFF that really predates first creation; no UTC/epoch underflow.
            stamp(&mut open, false, 2, 200_000_000, true);
            assert_eq!(kirin_hypha_get_signal_state(&mut open), 2);
            stamp(&mut open, true, 3, 0, false);
            assert_eq!(kirin_hypha_get_signal_state(&mut open), 0);
            // Short OFF crossing a replacement is still short. A real true
            // edge starts a new generation, and cannot be undone by old OFF.
            stamp(&mut old, false, 8, 0, false);
            stamp(&mut new, false, 8, 199_999_999, true);
            assert_eq!(kirin_hypha_get_signal_state(&mut new), 0);
            stamp(&mut new, true, 9, 0, false);
            X2_TEST_ELAPSED.with(|clock| clock.set(Some(600_000_000)));
            stamp(&mut old, false, 8, 600_000_000, false);
            stamp(&mut new, false, 8, 600_000_000, true);
            assert_eq!(kirin_hypha_get_signal_state(&mut old), 2);
            assert_eq!(kirin_hypha_get_signal_state(&mut new), 0);
            // Continuous OFF restored with the same age on a separate fresh handle.
            X2_TEST_ELAPSED.with(|clock| clock.set(Some(10)));
            stamp(&mut rebuilt, false, 8, 200_000_000, true);
            assert_eq!(kirin_hypha_get_signal_state(&mut rebuilt), 2);
            // Explicit audio bypass is still an immediate RT store, even when fresh.
            kirin_hypha_set_signal_state(&mut new, 2);
            assert_eq!(kirin_hypha_get_signal_state(&mut new), 2);
            kirin_hypha_set_signal_state(&mut new, 1);
            assert_eq!(kirin_hypha_get_signal_state(&mut new), 1);
        }
        X2_TEST_ELAPSED.with(|clock| clock.set(None));
    }

    #[test]
    fn null_signal_state_calls_fail_closed() {
        unsafe {
            kirin_hypha_set_signal_state(std::ptr::null_mut(), 1);
            kirin_hypha_set_host_component_active(std::ptr::null_mut(), false);
            assert_eq!(kirin_hypha_get_signal_state(std::ptr::null_mut()), 0);
        }
    }
}

#[cfg(test)]
#[path = "meter_activity_ffi_tests.rs"]
mod activity_tests;

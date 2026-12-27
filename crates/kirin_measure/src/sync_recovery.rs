//! Poison recovery for non-real-time worker state.
//!
//! These locks are never taken by the Audio Thread. A Measure Thread panic may poison a shared
//! result mutex; recovering only the guard is insufficient because the poison flag would keep the
//! restarted producer from publishing forever. Worker-side recovery therefore clears the flag at
//! the same boundary where the last complete value is recovered.

use std::sync::{Mutex, MutexGuard, TryLockError};

pub(crate) fn lock_recover<'a, T>(mutex: &'a Mutex<T>, context: &str) -> MutexGuard<'a, T> {
    match mutex.lock() {
        Ok(guard) => guard,
        Err(poisoned) => {
            log::warn!("[{context}] recovered poisoned worker-state mutex");
            mutex.clear_poison();
            poisoned.into_inner()
        }
    }
}

/// On a normal result-writer tick a poisoned measurement cannot be used
/// as the previous value, even if the following observation is rejected.
pub(crate) fn lock_replace_poisoned<'a, T: Default>(
    mutex: &'a Mutex<T>,
    context: &str,
) -> MutexGuard<'a, T> {
    match mutex.lock() {
        Ok(guard) => guard,
        Err(poisoned) => {
            let mut guard = poisoned.into_inner();
            *guard = T::default();
            log::warn!("[{context}] discarded poisoned result before reuse");
            mutex.clear_poison();
            guard
        }
    }
}

/// Try a worker update without blocking. A poisoned value remains unreadable
/// until the same guarded operation has applied a complete valid replacement.
pub(crate) fn try_lock_recover_if<T>(
    mutex: &Mutex<T>,
    context: &str,
    apply: impl FnOnce(&mut T) -> bool,
) -> bool {
    match mutex.try_lock() {
        Ok(mut guard) => apply(&mut guard),
        Err(TryLockError::WouldBlock) => false,
        Err(TryLockError::Poisoned(poisoned)) => {
            let mut guard = poisoned.into_inner();
            if !apply(&mut guard) {
                return false;
            }
            log::warn!("[{context}] replaced poisoned worker-state value");
            mutex.clear_poison();
            true
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::Arc;

    #[test]
    fn result_writer_does_not_recover_a_stale_measurement_as_previous() {
        let value = Mutex::new(Some(7_u32));
        let _ = std::panic::catch_unwind(|| {
            let _held = value.lock().unwrap();
            panic!("poisoned result fixture");
        });
        let previous = lock_replace_poisoned(&value, "test");
        assert!(previous.is_none());
        drop(previous);
        assert_eq!(*value.try_lock().unwrap(), None);
        *value.lock().unwrap() = Some(8);
        assert_eq!(*lock_replace_poisoned(&value, "test"), Some(8));
    }

    #[test]
    fn recovery_clears_poison_for_the_restarted_producer() {
        let value = Arc::new(Mutex::new(7_u32));
        let poison_target = Arc::clone(&value);
        let _ = std::thread::spawn(move || {
            let _guard = poison_target.lock().unwrap();
            panic!("poison fixture");
        })
        .join();
        assert!(value.is_poisoned());

        *lock_recover(&value, "test") = 8;

        assert!(!value.is_poisoned());
        assert_eq!(*value.lock().unwrap(), 8);
    }

    #[test]
    fn try_recovery_clears_poison_and_leaves_a_busy_mutex_pending() {
        let value = Arc::new(Mutex::new(7_u32));
        let held = value.lock().unwrap();
        assert!(!try_lock_recover_if(&value, "test", |_| panic!(
            "busy guard applied"
        )));
        drop(held);

        let poison_target = Arc::clone(&value);
        let _ = std::thread::spawn(move || {
            let _guard = poison_target.lock().unwrap();
            panic!("poison fixture");
        })
        .join();
        assert!(value.is_poisoned());

        assert!(!try_lock_recover_if(&value, "test", |_| false));
        assert!(value.is_poisoned());
        assert!(try_lock_recover_if(&value, "test", |value| {
            *value = 9;
            true
        }));

        assert!(!value.is_poisoned());
        assert_eq!(*value.lock().unwrap(), 9);
    }
}

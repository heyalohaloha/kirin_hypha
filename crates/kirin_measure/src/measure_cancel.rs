//! Cooperative cancellation for a non-RT measurement calculation only.
use std::{
    cell::Cell,
    sync::atomic::{AtomicBool, Ordering},
};
thread_local! { static CURRENT: Cell<*const AtomicBool> = const { Cell::new(std::ptr::null()) }; }
pub fn cancelled() -> bool {
    CURRENT.with(|c| {
        let p = c.get();
        !p.is_null() && unsafe { (*p).load(Ordering::Acquire) }
    })
}
/// Runs `f` with `token` as this thread's stop mark.
///
/// # Safety
/// `token` is null or stays live until `f` returns.
pub unsafe fn with_token<T>(token: *const AtomicBool, f: impl FnOnce() -> T) -> T {
    struct Reset(*const AtomicBool);
    impl Drop for Reset {
        fn drop(&mut self) {
            CURRENT.with(|c| c.set(self.0));
        }
    }
    let previous = CURRENT.with(|c| c.replace(token));
    let _reset = Reset(previous);
    f()
}

#[cfg(test)]
#[test]
fn scope_is_local_and_restored() {
    let flag = AtomicBool::new(false);
    assert!(!cancelled());
    unsafe {
        with_token(&flag, || {
            assert!(!cancelled());
            flag.store(true, Ordering::Release);
            assert!(cancelled());
            assert!(!std::thread::spawn(cancelled).join().unwrap());
        });
    }
    assert!(!cancelled());
}

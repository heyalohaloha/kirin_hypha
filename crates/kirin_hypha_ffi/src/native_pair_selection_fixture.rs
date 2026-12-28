//! Native tests only: simulate a conflicting writer precisely at ownership inspection.
use super::*;
use std::cell::Cell;
use std::fs::{File, OpenOptions};
use std::path::Path;

thread_local! {
    static STATE: Cell<u8> = const { Cell::new(0) };
}

#[no_mangle]
pub extern "C" fn kirin_hypha_test_arm_auto_pair_contention() {
    let _ = catch_unwind(AssertUnwindSafe(|| STATE.set(1)));
}

#[no_mangle]
pub extern "C" fn kirin_hypha_test_auto_pair_contention_state() -> u8 {
    catch_unwind(AssertUnwindSafe(|| STATE.get())).unwrap_or(3)
}

pub(super) fn hold_once(root: &Path, id: &str) -> Option<File> {
    if STATE.get() != 1 {
        return None;
    }
    STATE.set(3); // Fail the test on any problem with the requested injection.
    if id.is_empty() || id.contains(['/', '\\', ':']) {
        return None;
    }
    let dir = root
        .join("pair_target")
        .join(current_host_process_id().to_string());
    std::fs::create_dir_all(&dir).ok()?;
    let file = OpenOptions::new()
        .read(true)
        .write(true)
        .create(true)
        .truncate(false)
        .open(dir.join(format!(".{id}.lock")))
        .ok()?;
    file.try_lock().ok()?;
    Some(file)
}

pub(super) fn record(lock: Option<File>, result: kirin_measure::ManualPairSelection) {
    if let Some(lock) = lock {
        if lock.unlock().is_ok() && result == kirin_measure::ManualPairSelection::Contended {
            STATE.set(2);
        }
    }
}

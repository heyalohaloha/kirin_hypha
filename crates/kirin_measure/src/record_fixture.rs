//! Process-local admission for paired writer tests. A file on disk alone can never grant entry.
use std::sync::{Condvar, Mutex};
use std::time::{Duration, Instant};

static SESSION: Mutex<Option<String>> = Mutex::new(None);
static RELEASED: Condvar = Condvar::new();

/// A previous fixture is released by its commit barrier, at the latest when the producer-ready
/// timeout ends. A test that stops a Record before it is ready (b127) must not refuse the next
/// test's Record in the same process: wait for that release by notification, never by polling.
const PREVIOUS_RELEASE_WAIT: Duration = Duration::from_millis(
    crate::capture_contract::CAPTURE_PRODUCER_READY_TIMEOUT.as_millis() as u64 + 2_000,
);

pub struct RecordFixture(String);

impl RecordFixture {
    pub fn acquire(generation: &crate::CaptureGeneration) -> Option<Self> {
        let [member] = generation.members.as_slice() else {
            return None;
        };
        if member.record_session_id.is_empty() {
            return None;
        }
        let deadline = Instant::now() + PREVIOUS_RELEASE_WAIT;
        let mut session = SESSION.lock().ok()?;
        while session.is_some() {
            let now = Instant::now();
            if now >= deadline {
                return None;
            }
            session = RELEASED.wait_timeout(session, deadline - now).ok()?.0;
        }
        *session = Some(member.record_session_id.clone());
        Some(Self(member.record_session_id.clone()))
    }
}

pub(crate) fn admits(signal: &crate::record_signal::RecordSignal) -> bool {
    !signal.capture_generation_id.is_empty()
        && SESSION
            .lock()
            .is_ok_and(|id| id.as_deref() == Some(signal.session_id.as_str()))
}

impl Drop for RecordFixture {
    fn drop(&mut self) {
        if let Ok(mut session) = SESSION.lock() {
            if session.as_ref() == Some(&self.0) {
                *session = None;
                RELEASED.notify_all();
            }
        }
    }
}

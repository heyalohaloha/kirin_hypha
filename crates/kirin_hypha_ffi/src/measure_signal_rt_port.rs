//! Owned, bounded handoff for the serial SIGNAL callback. This may transport
//! fully prepared work, but grants no host, PRE write, or POST mute authority.
use rtrb::{Consumer, Producer, PushError, RingBuffer};
use std::num::NonZeroU64;
use std::sync::{
    atomic::{AtomicU64, Ordering},
    Arc,
};

struct Entry<T> {
    generation: NonZeroU64,
    payload: Box<T>,
}

/// Owns allocation, stop request and reclaim off RT.
pub struct SignalControlPort<T: Send> {
    submit: Producer<Entry<T>>,
    finished: Consumer<Entry<T>>,
    allowed: Arc<AtomicU64>,
    latest_generation: u64,
    outstanding: Option<NonZeroU64>,
}

/// One serial callback owner. Must be destroyed off RT after callbacks stop.
pub struct SignalAudioPort<T: Send> {
    pending: Consumer<Entry<T>>,
    return_to_control: Producer<Entry<T>>,
    allowed: Arc<AtomicU64>,
    current: Option<Entry<T>>,
    pending_return: Option<Entry<T>>,
}

/// Allocate both bounded queues before the audio callback can see either.
pub fn prepare<T: Send>() -> (SignalControlPort<T>, SignalAudioPort<T>) {
    let (submit, pending) = RingBuffer::new(1);
    let (return_to_control, finished) = RingBuffer::new(1);
    let allowed = Arc::new(AtomicU64::new(0));
    (
        SignalControlPort {
            submit,
            finished,
            allowed: Arc::clone(&allowed),
            latest_generation: 0,
            outstanding: None,
        },
        SignalAudioPort {
            pending,
            return_to_control,
            allowed,
            current: None,
            pending_return: None,
        },
    )
}

impl<T: Send> SignalControlPort<T> {
    /// At most one outstanding state. A failed offer returns the exact object.
    pub fn offer(&mut self, generation: NonZeroU64, payload: Box<T>) -> Result<(), Box<T>> {
        if self.outstanding.is_some() || generation.get() <= self.latest_generation {
            return Err(payload);
        }
        self.allowed.store(generation.get(), Ordering::Release);
        match self.submit.push(Entry {
            generation,
            payload,
        }) {
            Ok(()) => {
                self.latest_generation = generation.get();
                self.outstanding = Some(generation);
                Ok(())
            }
            Err(PushError::Full(entry)) => {
                self.allowed.store(0, Ordering::Release);
                Err(entry.payload)
            }
        }
    }

    /// Mark this command revoked without blocking the callback or opening another.
    pub fn revoke(&mut self, generation: NonZeroU64) -> bool {
        if self.outstanding != Some(generation) {
            return false;
        }
        self.allowed.store(0, Ordering::Release);
        true
    }

    /// Disposals and verdict handling belong to this thread, not the callback.
    pub fn reclaim(&mut self) -> Option<(NonZeroU64, Box<T>)> {
        let entry = self.finished.pop().ok()?;
        self.allowed.store(0, Ordering::Release);
        self.outstanding = None;
        Some((entry.generation, entry.payload))
    }
}

impl<T: Send> Drop for SignalControlPort<T> {
    fn drop(&mut self) {
        self.allowed.store(0, Ordering::Release);
    }
}

impl<T: Send> SignalAudioPort<T> {
    /// PRE can retire immediately: it must never emit an additional sample
    /// after observing revocation. This is not the POST mute release API.
    pub fn current_at_block(&mut self) -> Option<&mut T> {
        if self.stage_one() && !self.current_is_allowed() {
            self.finish_block();
            return None;
        }
        self.current.as_mut().map(|entry| entry.payload.as_mut())
    }

    /// POST may only finish after the separate stop/tail policy. Revocation
    /// cancels measurement but does not grant release of output suppression.
    pub fn current_for_post_drain(&mut self) -> Option<(&mut T, bool)> {
        if !self.stage_one() {
            return None;
        }
        let allowed = self.current_is_allowed();
        self.current
            .as_mut()
            .map(|entry| (entry.payload.as_mut(), allowed))
    }

    fn stage_one(&mut self) -> bool {
        if self.pending_return.is_some() {
            let _ = self.try_return();
            return false;
        }
        if self.current.is_none() {
            self.current = self.pending.pop().ok();
        }
        self.current.is_some()
    }

    pub(super) fn current_is_allowed(&self) -> bool {
        self.current
            .as_ref()
            .is_some_and(|entry| self.allowed.load(Ordering::Acquire) == entry.generation.get())
    }

    /// Never destroy the last owner on RT, even if the non-RT receiver lags.
    pub fn finish_block(&mut self) {
        if self.pending_return.is_none() {
            self.pending_return = self.current.take();
            let _ = self.try_return();
        }
    }

    fn try_return(&mut self) -> bool {
        let Some(entry) = self.pending_return.take() else {
            return true;
        };
        match self.return_to_control.push(entry) {
            Ok(()) => true,
            Err(PushError::Full(entry)) => {
                self.pending_return = Some(entry);
                false
            }
        }
    }
}

#[path = "measure_signal_post_hold.rs"]
pub mod hold;

#[path = "measure_signal_rt_pre.rs"]
pub mod pre;

#[path = "measure_signal_rt_post.rs"]
pub mod post;

#[path = "measure_signal_rt_ffi.rs"]
pub mod native;

#[path = "measure_signal_rt_trial.rs"]
pub mod trial;

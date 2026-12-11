//! A past publication is not permission to apply another request.
use super::{owned_file, request, Cause, WatchMetadata, Writer};
use std::sync::atomic::{AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, TryLockError};

#[derive(Default)]
pub(super) struct LocalEdits {
    active: AtomicUsize,
    version: AtomicU64,
}

pub(super) struct LocalEdit<'a>(&'a LocalEdits);

impl LocalEdits {
    // Existing message-thread projection setters only, never the audio callback.
    pub(super) fn begin(&self) -> LocalEdit<'_> {
        self.active.fetch_add(1, Ordering::SeqCst);
        LocalEdit(self)
    }

    pub(super) fn stable(&self) -> Option<u64> {
        if self.active.load(Ordering::SeqCst) != 0 {
            return None;
        }
        let version = self.version.load(Ordering::SeqCst);
        (self.active.load(Ordering::SeqCst) == 0 && self.version.load(Ordering::SeqCst) == version)
            .then_some(version)
    }
}

impl Drop for LocalEdit<'_> {
    fn drop(&mut self) {
        self.0.version.fetch_add(1, Ordering::SeqCst);
        self.0.active.fetch_sub(1, Ordering::SeqCst);
    }
}

#[derive(Default)]
pub(super) struct ReverseTick {
    pub(super) metadata_current: bool,
    pub(super) offer: bool,
    pub(super) owns_origin: bool,
    pub(super) defer_view: bool,
    pub(super) acks: Vec<request::Ack>,
    defer_suspend: bool,
}

impl WatchMetadata {
    pub(super) fn reverse_tick(
        &self,
        writer: &mut Writer,
        target: Option<&request::Target>,
        file: Option<&owned_file::OwnedRequest>,
        offline: bool,
    ) -> ReverseTick {
        let mut tick = ReverseTick::default();
        match self.inner.try_lock() {
            Ok(row) => {
                tick.metadata_current = true;
                writer.metadata = Arc::clone(&row);
                writer.projection_version = self.local_view_edits.stable();
                // A producer has started an edit but may still be waiting for this row's lock.
                // Do not let a half-observed view determine request ownership or acknowledgments.
                if writer.projection_version.is_none() {
                    return tick;
                }
                // An entering BLIND barrier is authoritative even before its
                // ordinary metadata arrives. A confirmed BLIND row keeps
                // the existing decline protocol.
                if self.blind_barrier.load(Ordering::Acquire) && !row.blind {
                    return tick;
                }
                if let Some(target) = target {
                    match self.reverse.try_lock() {
                        Ok(mut reverse) => {
                            reverse.align_owner(target.clone(), offline);
                            reverse.receive(
                                &row,
                                file.map(request::VerifiedBytes::from_owned_file),
                                false, // FFI take/finish recheck current Record state.
                            );
                            tick.owns_origin = reverse.owns_request_origin(&row);
                            tick.acks = reverse.acks();
                            tick.offer = true;
                        }
                        Err(TryLockError::WouldBlock) => {
                            // Taking the mutex a second time must not turn known contention
                            // into an owner retirement.
                            tick.defer_suspend = true;
                            tick.defer_view = writer.holds_same_view(target);
                        }
                        Err(TryLockError::Poisoned(_)) => {}
                    }
                }
            }
            Err(TryLockError::WouldBlock) => self.busy_metadata(writer, target, offline, &mut tick),
            Err(TryLockError::Poisoned(_)) => {}
        }
        if !tick.offer && !tick.defer_suspend && self.reverse_enabled.load(Ordering::Acquire) {
            if let Ok(mut reverse) = self.reverse.try_lock() {
                reverse.suspend();
            }
        }
        tick
    }

    fn busy_metadata(
        &self,
        writer: &Writer,
        target: Option<&request::Target>,
        offline: bool,
        tick: &mut ReverseTick,
    ) {
        let Some(target) = target else { return };
        let previous = writer.last_reverse_offer.as_ref() == Some(target);
        match self.reverse.try_lock() {
            Ok(reverse) if reverse.matches_active_owner(target) => {
                tick.defer_suspend = true;
                if offline || writer.metadata.blind || self.blind_barrier.load(Ordering::Acquire) {
                    return;
                }
                // A normal prior offer is not itself a receipt or a new grant.
                if !writer.holds_same_view(target) {
                    tick.offer = previous && !matches!(writer.metadata.cause, Cause::Request(_));
                    return;
                }
                if !reverse.owns_request_origin(&writer.metadata) {
                    return; // Current reverse state positively changed owner/window.
                }
                let stable = self.local_view_edits.stable();
                if stable.is_none() || writer.projection_version != stable {
                    tick.defer_view = true; // No external view/ACK without a current witness.
                    return;
                }
                let Some((_, seq)) = writer.published_view else {
                    return;
                };
                tick.acks = reverse
                    .acks()
                    .into_iter()
                    .filter(|ack| {
                        ack.code == request::Code::Applied
                            && ack.seq == seq
                            && writer.last_published_acks.contains(ack)
                    })
                    .collect();
                if let Cause::Request(origin) = writer.metadata.cause {
                    if !tick
                        .acks
                        .iter()
                        .any(|ack| ack.request_id.as_bytes() == origin)
                    {
                        tick.acks.clear();
                        tick.defer_view = true;
                        return;
                    }
                }
                tick.owns_origin = true;
                tick.offer = true;
            }
            Err(TryLockError::WouldBlock) if previous => {
                tick.defer_suspend = true;
                tick.defer_view = writer.holds_same_view(target);
            }
            _ => {}
        }
    }
}

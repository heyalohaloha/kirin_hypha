//! The local reverse reader requires fresh consent from the shell's shared preference.
use super::{owned_file, WatchMetadata};
use std::path::Path;
use std::sync::{atomic::Ordering, OnceLock};

pub(super) type SharedPermission = OnceLock<extern "C" fn() -> u8>;

impl WatchMetadata {
    /// Installed only by the local shell and called by its existing non-audio writer.
    pub fn bind_shared_reverse_permission(&self, check: extern "C" fn() -> u8) {
        if self.shared_reverse_permission.get().is_none() {
            let _ = self.shared_reverse_permission.set(check);
        }
    }

    pub(super) fn probe_with_shared_permission(
        &self,
        path: &Path,
        instance: &str,
    ) -> Option<Option<owned_file::OwnedRequest>> {
        if !self.reverse_enabled.load(Ordering::Acquire)
            || self.shared_reverse_permission.get().map(|check| check()) != Some(1)
            || !self.reverse_enabled.load(Ordering::Acquire)
        {
            return None;
        }

        #[cfg(test)]
        self.request_probe_count.fetch_add(1, Ordering::Relaxed);
        owned_file::probe_owned(path, instance, || {
            #[cfg(test)]
            self.request_reader_count.fetch_add(1, Ordering::Relaxed);
        })
    }
}

#[cfg(all(test, target_os = "macos"))]
pub(super) fn assert_denied_control_states(
    metadata: &WatchMetadata,
    mut no_offer: impl FnMut() -> bool,
) {
    use std::sync::atomic::AtomicU8;
    static SHARED: AtomicU8 = AtomicU8::new(0);
    extern "C" fn read_shared() -> u8 {
        std::panic::catch_unwind(|| SHARED.load(Ordering::Relaxed)).unwrap_or(0)
    }
    let mut check_closed = || {
        assert!(no_offer());
        assert_eq!(metadata.request_probe_count.load(Ordering::Relaxed), 0);
        assert_eq!(metadata.request_reader_count.load(Ordering::Relaxed), 0);
        assert!(metadata.take_reverse_request(11, false).is_none());
    };
    check_closed(); // No permission reader.
    metadata.bind_shared_reverse_permission(read_shared);
    for unconfirmed in [0, 2] {
        SHARED.store(unconfirmed, Ordering::Relaxed);
        check_closed();
    }
    SHARED.store(1, Ordering::Relaxed); // Existing normal-use positive check follows.
}

#[cfg(all(test, target_os = "macos"))]
pub(super) fn assert_one_reader_entry(metadata: &WatchMetadata) {
    assert_eq!(metadata.request_probe_count.load(Ordering::Relaxed), 1);
    assert_eq!(metadata.request_reader_count.load(Ordering::Relaxed), 1);
}

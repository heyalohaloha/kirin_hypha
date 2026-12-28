//! A local no-redraw confirmation can retry only before any request state was consumed.
use super::*;
use std::sync::TryLockError;

#[repr(u8)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CurrentAck {
    Terminal = 0,
    Confirmed = 1,
    Contended = 2,
}

impl WatchMetadata {
    #[doc(hidden)]
    pub fn confirm_current_reverse_request(
        &self,
        id: u64,
        ticket: u64,
        recording: bool,
    ) -> CurrentAck {
        use CurrentAck::{Confirmed, Contended, Terminal};
        let eligible = || {
            self.reverse_enabled.load(Ordering::Acquire)
                && !self.blind_barrier.load(Ordering::Acquire)
        };
        if !eligible() {
            return Terminal;
        }
        let row = match self.inner.try_lock() {
            Ok(row) => row,
            Err(TryLockError::WouldBlock) if eligible() => return Contended,
            Err(_) => return Terminal,
        };
        let mut state = match self.reverse.try_lock() {
            Ok(state) => state,
            Err(TryLockError::WouldBlock) if eligible() => return Contended,
            Err(_) => return Terminal,
        };
        if !eligible() {
            return Terminal;
        }
        let Some((window, held, _, Some(original))) = state.taken.as_ref() else {
            return Terminal;
        };
        if *original == 0
            || window.id != id
            || *held != ticket
            || state.window != Some(*window)
            || row.opened != Some(window.opened)
        {
            return Terminal;
        }
        let original = *original;
        let Some(now) = state.now(&row, recording) else {
            return Terminal;
        };
        if !same_published_sequence(original, now.visible_page_seq) || !eligible() {
            return Terminal;
        }
        let Some((_, _, action, _)) = state.taken.take() else {
            return Terminal;
        };
        state.retain_display_receipt(&row);
        if state.state.confirm_current(action, &now) {
            Confirmed
        } else {
            Terminal
        }
    }
}

fn same_published_sequence(original: u64, current: Option<u64>) -> bool {
    original != 0 && current == Some(original)
}

const _: () = assert!(core::mem::size_of::<CurrentAck>() == 1);

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn same_view_ack_carries_only_the_original_live_sequence() {
        assert!(same_published_sequence(17, Some(17)));
        for later in [None, Some(0), Some(16), Some(18)] {
            assert!(!same_published_sequence(17, later));
        }
        assert!(!same_published_sequence(0, Some(0)));
    }

    fn published(expired: bool) -> (WatchMetadata, WatchView) {
        use crate::watch_link::request::same_view_ack_fixture::admitted;
        let metadata = WatchMetadata::default();
        let page = WatchView::from_codes(1, 1, 1, 0).unwrap();
        let sample = clock().unwrap();
        let window = Window {
            id: 11,
            opened: 1,
            generation: 5,
            since: sample,
        };
        let (target, state, action) = admitted(page, window.generation, sample, expired);
        metadata.reverse_enabled.store(true, Ordering::Release);
        metadata.set_window(Some(window.opened), Some(page));
        {
            let mut local = metadata.reverse.lock().unwrap();
            assert!(local.transition_opt_in(true, || Some(sample)));
            local.window = Some(window);
            local.target = Some(target);
            local.state = state;
            local.taken = Some((window, 7, action, Some(17)));
            local.published_view = Some((page, 17));
        }
        (metadata, page)
    }

    #[test]
    fn same_view_ack_one_contention_then_one_original_receipt() {
        let (metadata, page) = published(false);
        let reverse = metadata.reverse.lock().unwrap();
        assert_eq!(
            metadata.confirm_current_reverse_request(11, 7, false),
            CurrentAck::Contended
        );
        drop(reverse);
        assert_eq!(
            metadata.confirm_current_reverse_request(11, 7, false),
            CurrentAck::Confirmed
        );
        assert_eq!(
            metadata.confirm_current_reverse_request(11, 7, false),
            CurrentAck::Terminal
        );
        let acks = metadata.reverse.lock().unwrap().acks();
        assert_eq!(acks.len(), 1);
        assert_eq!(acks[0].request_id, "local-test");
        assert_eq!(acks[0].code, Code::Applied);
        assert_eq!(acks[0].seq, 17);
        assert_eq!(metadata.inner.lock().unwrap().view, Some(page));
    }

    #[test]
    fn same_view_ack_stops_when_lifetime_or_published_view_changed() {
        for variant in 0..6 {
            let (metadata, page) = published(variant == 5);
            {
                let mut reverse = metadata.reverse.lock().unwrap();
                match variant {
                    0 => reverse.window = None,
                    1 => reverse.enabled_since = None,
                    2 => reverse.published_view = Some((page, 18)),
                    3 => metadata.reverse_enabled.store(false, Ordering::Release),
                    _ => {}
                }
            }
            assert_eq!(
                metadata.confirm_current_reverse_request(11, 7, variant == 4),
                CurrentAck::Terminal
            );
            assert!(metadata.reverse.lock().unwrap().acks().is_empty());
        }
    }

    #[test]
    fn same_view_ack_classifies_only_preconfirmation_lock_contention() {
        let metadata = WatchMetadata::default();
        let confirm = || metadata.confirm_current_reverse_request(1, 1, false);
        let row = metadata.inner.lock().unwrap();
        assert_eq!(confirm(), CurrentAck::Terminal);
        metadata.reverse_enabled.store(true, Ordering::Release);
        assert_eq!(confirm(), CurrentAck::Contended);
        drop(row);

        let reverse = metadata.reverse.lock().unwrap();
        assert_eq!(confirm(), CurrentAck::Contended);
        metadata.blind_barrier.store(true, Ordering::Release);
        assert_eq!(confirm(), CurrentAck::Terminal);
        drop(reverse);

        metadata.blind_barrier.store(false, Ordering::Release);
        assert_eq!(confirm(), CurrentAck::Terminal); // There was never any admitted ticket.
    }
}

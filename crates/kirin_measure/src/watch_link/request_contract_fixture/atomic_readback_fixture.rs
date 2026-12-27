//! In-memory ABI/state model, compiled only for unit tests.
use super::super::WatchView;
use std::sync::Mutex;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(C)]
struct OutTicket {
    ticket: u64,
    coords: [u8; 4],
    reserved: [u8; 4],
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Window {
    owner_epoch: u64,
    window_id: u64,
    generation: u64,
    opened: u64,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct ViewWord {
    view: WatchView,
    seq: u64,
    cause: &'static str,
    opened: u64,
    touched: u64,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Ack {
    request_id: &'static str,
    seq: u64,
}

#[derive(Clone, Copy)]
struct Pending {
    window: Window,
    ticket: OutTicket,
    request_id: &'static str,
    prior: ViewWord,
    taken: bool,
}

struct State {
    window: Window,
    visible: Option<ViewWord>,
    pending: Option<Pending>,
    ack: Option<Ack>,
    next_ticket: u64,
}

struct Model(Mutex<State>);
impl Model {
    fn new(window: Window, visible: ViewWord) -> Self {
        Self(Mutex::new(State {
            window,
            visible: Some(visible),
            pending: None,
            ack: None,
            next_ticket: 0,
        }))
    }
    fn replace(&self, window: Window, visible: Option<ViewWord>) {
        let mut state = self.0.lock().unwrap();
        state.window = window;
        state.visible = visible;
        state.pending = None;
        state.ack = None;
    }
    fn stage(&self, request_id: &'static str, coords: [u8; 4]) -> Option<()> {
        let mut state = self.0.try_lock().ok()?;
        if state.pending.is_some() || decode(coords).is_none() {
            return None;
        }
        let prior = state.visible?;
        state.next_ticket = state.next_ticket.checked_add(1)?;
        state.pending = Some(Pending {
            window: state.window,
            request_id,
            prior,
            taken: false,
            ticket: OutTicket {
                ticket: state.next_ticket,
                coords,
                reserved: [0; 4],
            },
        });
        Some(())
    }
    fn take(&self, window: Window) -> Option<OutTicket> {
        let mut state = self.0.try_lock().ok()?;
        if state.window != window || state.visible.is_none() {
            return None;
        }
        let pending = state.pending.as_mut()?;
        if pending.taken || pending.window != window {
            return None;
        }
        pending.taken = true;
        Some(pending.ticket)
    }

    // Model one nonblocking transaction. The observation is supplied by a synthetic editor;
    // this is neither a native getter nor an exported ABI symbol.
    fn applied(
        &self,
        window: Window,
        ticket: u64,
        opened: u64,
        touched: u64,
        observed: [u8; 4],
    ) -> Option<()> {
        let mut state = self.0.try_lock().ok()?;
        let pending = state.pending?;
        let old = state.visible?;
        if state.window != window
            || pending.window != window
            || pending.ticket.ticket != ticket
            || !pending.taken
            || old != pending.prior
            || opened == 0
            || opened != window.opened
            || touched < old.touched
            || touched < opened
            || observed != pending.ticket.coords
        {
            return None;
        }
        let actual = decode(observed)?;
        let (view, seq) = if actual == old.view {
            (old, old.seq)
        } else {
            let seq = old.seq.checked_add(1)?;
            (
                ViewWord {
                    view: actual,
                    seq,
                    cause: pending.request_id,
                    opened,
                    touched,
                },
                seq,
            )
        };
        // The cause here is typed as the exact request ID; the intended wire adapter adds the
        // "request:" prefix. View and acknowledgement become visible through the same lock.
        (state.visible, state.ack, state.pending) = (
            Some(view),
            Some(Ack {
                request_id: pending.request_id,
                seq,
            }),
            None,
        );
        Some(())
    }
    fn snapshot(&self) -> (Option<ViewWord>, Option<Ack>) {
        let state = self.0.lock().unwrap();
        (state.visible, state.ack)
    }
}
fn decode([domain, page, target, range]: [u8; 4]) -> Option<WatchView> {
    WatchView::from_codes(domain, page, target, range)
}

const A: Window = Window {
    owner_epoch: 101,
    window_id: 1,
    generation: 7,
    opened: 10,
};
const B: Window = Window {
    owner_epoch: 101,
    window_id: 2,
    generation: 8,
    opened: 20,
};
const LEVEL: [u8; 4] = [1, 1, 1, 0];
const TIME: [u8; 4] = [2, 3, 1, 1];
const FREQ: [u8; 4] = [3, 8, 1, 0];
fn initial(window: Window) -> ViewWord {
    ViewWord {
        view: decode(LEVEL).unwrap(),
        seq: 41,
        cause: "user",
        opened: window.opened,
        touched: window.opened,
    }
}

#[test]
fn wrong_window_ticket_view_and_stale_focus_never_publish_half_a_pair() {
    let m = Model::new(A, initial(A));
    m.stage("request-a", TIME).unwrap();
    assert_eq!(m.take(B), None);
    let out = m.take(A).unwrap();
    assert_eq!(std::mem::size_of::<OutTicket>(), 16);
    assert_eq!(out.reserved, [0; 4]);
    for rejected in [
        m.applied(B, out.ticket, 20, 21, TIME),
        m.applied(A, out.ticket + 1, 10, 11, TIME),
        m.applied(A, out.ticket, 10, 11, FREQ),
        m.applied(A, out.ticket, 9, 11, TIME),
        m.applied(A, out.ticket, 10, 9, TIME),
    ] {
        assert_eq!(rejected, None);
    }
    assert_eq!(m.snapshot(), (Some(initial(A)), None));
    assert_eq!(m.applied(A, out.ticket, 10, 11, TIME), Some(()));
    assert_eq!(
        m.snapshot(),
        (
            Some(ViewWord {
                view: decode(TIME).unwrap(),
                seq: 42,
                cause: "request-a",
                opened: 10,
                touched: 11
            }),
            Some(Ack {
                request_id: "request-a",
                seq: 42
            })
        )
    );
    assert_eq!(m.applied(A, out.ticket, 10, 12, TIME), None);
}

#[test]
fn two_editors_interleaved_and_reopened_generation_do_not_reuse_last_ticket() {
    let m = Model::new(A, initial(A));
    m.stage("request-a", TIME).unwrap();
    let a = m.take(A).unwrap();
    m.replace(B, Some(initial(B)));
    m.stage("request-b", FREQ).unwrap();
    let b = m.take(B).unwrap();
    assert_ne!(a.ticket, b.ticket);
    assert_eq!(m.applied(A, a.ticket, 10, 11, TIME), None);
    assert_eq!(m.applied(B, a.ticket, 20, 21, FREQ), None);
    assert_eq!(m.applied(B, b.ticket, 20, 21, FREQ), Some(()));
    assert_eq!(m.snapshot().1.unwrap().request_id, "request-b");
    let reopen = Window { generation: 9, ..B };
    m.replace(reopen, Some(initial(reopen)));
    m.stage("reopened", TIME).unwrap();
    let newer = m.take(reopen).unwrap();
    assert_eq!(m.applied(B, newer.ticket, 20, 21, TIME), None);
    assert_eq!(m.applied(reopen, b.ticket, 20, 21, TIME), None);
    assert_eq!(m.snapshot(), (Some(initial(reopen)), None));
}

#[test]
fn same_view_keeps_prior_cause_timing_and_seq_hidden_gets_no_ticket() {
    let m = Model::new(A, initial(A));
    m.stage("already", LEVEL).unwrap();
    let ticket = m.take(A).unwrap().ticket;
    assert_eq!(m.applied(A, ticket, 10, 11, LEVEL), Some(()));
    assert_eq!(
        m.snapshot(),
        (
            Some(initial(A)),
            Some(Ack {
                request_id: "already",
                seq: 41
            })
        )
    );
    m.replace(B, None);
    assert_eq!(m.stage("closed", TIME), None);
    assert_eq!(m.take(B), None);
    assert_eq!(m.snapshot(), (None, None));
}

#[test]
fn contended_transaction_does_not_wait_or_mutate() {
    let m = Model::new(A, initial(A));
    m.stage("bounded", TIME).unwrap();
    let out = m.take(A).unwrap();
    {
        let guard = m.0.lock().unwrap();
        assert_eq!(m.applied(A, out.ticket, 10, 11, TIME), None);
        assert_eq!(guard.visible, Some(initial(A)));
        assert_eq!(guard.ack, None);
    }
    assert_eq!(m.applied(A, out.ticket, 10, 11, TIME), Some(()));
}

#[test]
fn owner_replacement_rejects_recycled_window_and_old_receipt() {
    let m = Model::new(A, initial(A));
    m.stage("retired-owner", TIME).unwrap();
    let old = m.take(A).unwrap();
    // The native window coordinates and local generation can repeat after an owner restart.
    let successor = Window {
        owner_epoch: 102,
        ..A
    };
    m.replace(successor, Some(initial(successor)));
    m.stage("active-owner", FREQ).unwrap();
    assert_eq!(m.take(A), None);
    let new = m.take(successor).unwrap();
    assert_eq!(m.applied(A, new.ticket, 10, 11, FREQ), None);
    assert_eq!(m.applied(successor, old.ticket, 10, 11, FREQ), None);
    assert_eq!(m.snapshot(), (Some(initial(successor)), None));
    assert_eq!(m.applied(successor, new.ticket, 10, 11, FREQ), Some(()));
    let published = m.snapshot();
    assert_eq!(
        published.1,
        Some(Ack {
            request_id: "active-owner",
            seq: 42
        })
    );
    assert_eq!(m.applied(successor, new.ticket, 10, 12, FREQ), None);
    assert_eq!(m.snapshot(), published);
}

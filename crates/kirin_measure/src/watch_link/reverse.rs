//! Engine-local opt-in request state. No file access occurs on the message thread.
use super::request::{
    self, Action, Clock, Code, Conditions, Decision, Now, Observation, Plan, Target,
};
use super::{Metadata, WatchMetadata, WatchView};
use std::sync::{atomic::Ordering, Arc, OnceLock};
use std::time::{Instant, SystemTime};

#[path = "same_view_ack.rs"]
mod same_view_ack;
pub use same_view_ack::CurrentAck;

#[derive(Clone, Copy)]
pub struct WatchRequest {
    pub ticket: u64,
    pub coordinates: [u8; 4],
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) struct Window {
    id: u64,
    opened: u64,
    generation: u64,
    since: Clock,
}

#[derive(Default)]
pub(super) struct Reverse {
    enabled_since: Option<Clock>,
    clock_floor: Option<Clock>,
    clock_sample_missing: bool,
    resume_after_wall_ms: u64,
    state: request::State,
    target: Option<Target>,
    window: Option<Window>,
    next_generation: u64,
    next_ticket: u64,
    queued: Option<Plan>,
    taken: Option<(Window, u64, Action, Option<u64>)>,
    wire_seq: u64,
    published_view: Option<(WatchView, u64)>,
    offline: bool,
}

fn clock() -> Option<Clock> {
    static ORIGIN: OnceLock<Instant> = OnceLock::new();
    Some(Clock {
        wall_ms: super::unix_ms(SystemTime::now())?,
        mono_ms: u64::try_from(ORIGIN.get_or_init(Instant::now).elapsed().as_millis()).ok()?,
    })
}

#[cfg(all(test, target_os = "macos"))]
pub(super) fn fixture_activation_clock() -> Option<Clock> {
    let mut before_request = clock()?;
    before_request.wall_ms = before_request.wall_ms.checked_sub(1)?;
    Some(before_request)
}

impl Reverse {
    pub(super) fn transition_opt_in(
        &mut self,
        enabled: bool,
        sample: impl FnOnce() -> Option<Clock>,
    ) -> bool {
        if enabled {
            if self.enabled_since.is_none() {
                self.enabled_since = sample();
                self.clock_floor = self.enabled_since;
            }
            return self.enabled_since.is_some();
        }
        // Same ordinary window and monotonic ticket allocation; no retained request or ACK.
        *self = Self {
            next_generation: self.next_generation,
            next_ticket: self.next_ticket,
            window: self.window,
            ..Self::default()
        };
        false
    }

    fn observe_clock(&mut self, sample: Option<Clock>) -> Option<u64> {
        self.enabled_since?;
        let previous = self.clock_floor;
        let prior_wall = previous.map_or(0, |value| value.wall_ms);
        let Some(sample) = sample else {
            self.clock_sample_missing = true;
            self.resume_after_wall_ms = self.resume_after_wall_ms.max(prior_wall);
            return None;
        };
        let expected = previous.and_then(|before| {
            before
                .wall_ms
                .checked_add(sample.mono_ms.checked_sub(before.mono_ms)?)
        });
        let continuous = !std::mem::take(&mut self.clock_sample_missing);
        if let Some(expected) =
            expected.filter(|ms| continuous && ms.abs_diff(sample.wall_ms) < 1_000)
        {
            let floor = expected.max(sample.wall_ms);
            self.clock_floor = Some(Clock {
                wall_ms: floor,
                ..sample
            });
            return Some(floor);
        }
        // Start another continuous interval without changing the user's opt-in.
        // On backward jumps, do not reopen timestamps the old interval could own.
        self.resume_after_wall_ms = self
            .resume_after_wall_ms
            .max(sample.wall_ms)
            .max(prior_wall)
            .max(expected.unwrap_or(0));
        self.clock_floor = Some(sample);
        None
    }

    fn now(&mut self, row: &Metadata, recording: bool) -> Option<Now> {
        let live = self.window.filter(|w| row.opened == Some(w.opened));
        let sample = clock();
        let Some(deadline_wall_ms) = self.observe_clock(sample) else {
            // Existing view and published ACK remain facts; no pending or
            // in-flight request may finish in the invalidated clock interval.
            self.state.discard_editor();
            self.queued = None;
            self.taken = None;
            return None;
        };
        let clock = sample?;
        let recent = row.touched.and_then(|touch| {
            let age = clock.wall_ms.saturating_sub(touch);
            (age < 1000).then(|| clock.mono_ms.saturating_sub(age))
        });
        Some(Now {
            target: self.target.clone()?,
            clock,
            deadline_wall_ms,
            resume_after_wall_ms: self.resume_after_wall_ms,
            enabled_since: Some(self.enabled_since?),
            editor_generation: live.map(|w| w.generation),
            window_since: live.map(|w| w.since),
            visible_page: live.and(row.view).map(WatchView::request_page),
            visible_page_seq: self
                .published_view
                .filter(|(view, _)| row.view == Some(*view))
                .map(|(_, seq)| seq),
            user_touch_mono_ms: recent,
            conditions: Conditions {
                enabled: true,
                blind: row.blind,
                offline: self.offline,
                record: recording,
                ..Default::default()
            },
        })
    }

    pub(super) fn bind_window_at(
        &mut self,
        id: u64,
        opened: u64,
        sample: impl FnOnce() -> Option<Clock>,
    ) {
        if opened == 0 {
            if self.window.is_some_and(|window| window.id == id) {
                self.window = None;
                self.invalidate();
            }
            return;
        }
        if self
            .window
            .is_some_and(|window| window.id == id && window.opened == opened)
        {
            return;
        }
        self.window =
            self.next_generation
                .checked_add(1)
                .zip(sample())
                .map(|(generation, since)| {
                    self.next_generation = generation;
                    Window {
                        id,
                        opened,
                        generation,
                        since,
                    }
                });
        self.invalidate();
    }

    pub(super) fn matches_active_owner(&self, target: &Target) -> bool {
        self.enabled_since.is_some() && self.target.as_ref() == Some(target)
    }

    pub(super) fn align_owner(&mut self, target: Target, offline: bool) {
        self.offline = offline;
        if self.target.as_ref() != Some(&target) {
            self.state.bind_owner(&target);
            self.target = Some(target);
            self.queued = None;
            self.taken = None;
            self.published_view = None;
            self.wire_seq = 0;
        }
    }

    pub(super) fn receive(
        &mut self,
        row: &Metadata,
        record: Option<request::VerifiedBytes<'_>>,
        recording: bool,
    ) {
        let Some(now) = self.now(row, recording) else {
            return;
        };
        self.retain_display_receipt(row);
        if let Some(seq) = self.next_seq() {
            if let Decision::Apply(plan) =
                self.state
                    .receive(&now, record, &[super::request_view::REGISTRATION], seq)
            {
                self.queued = Some(plan);
            }
        }
    }
    pub(super) fn published_for(
        &mut self,
        target: &Target,
        wire: u64,
        view: Option<(WatchView, u64)>,
    ) {
        if self.target.as_ref() != Some(target) {
            return;
        }
        self.wire_seq = wire;
        self.published_view = view;
    }
    pub(super) fn owns_request_origin(&self, row: &Metadata) -> bool {
        self.target.is_some()
            && self.target == row.request_owner
            && self.window.is_some()
            && row.request_window == self.window
            && self
                .window
                .is_some_and(|window| row.opened == Some(window.opened))
    }
    fn retain_display_receipt(&mut self, row: &Metadata) {
        let origin = match row.cause {
            super::Cause::Request(id) if self.owns_request_origin(row) => Some(id),
            _ => None,
        };
        self.state.retain_applied_for(origin);
    }
    pub(super) fn acks(&self) -> Vec<request::Ack> {
        self.state.acks().cloned().collect()
    }
    fn next_seq(&self) -> Option<u64> {
        self.wire_seq
            .max(self.state.latest_publication_seq())
            .checked_add(1)
    }
    pub(super) fn suspend(&mut self) {
        self.target = None;
        self.invalidate();
        self.published_view = None;
    }
    fn invalidate(&mut self) {
        self.state.discard_editor();
        self.queued = None;
        self.taken = None;
        self.published_view = None;
    }
}

impl WatchMetadata {
    pub fn set_reverse_accepts(&self, enabled: bool) {
        let enabled = enabled && super::owned_file::SUPPORTED;
        if enabled && self.reverse_enabled.load(Ordering::Acquire) {
            return; // Steady message-thread polling is not a new opt-in.
        }
        if !enabled {
            // Opt-out closes the door first; the state is cleared once the lock is free.
            self.reverse_enabled.store(false, Ordering::Release);
        }
        let Ok(mut state) = self.reverse.lock() else {
            self.reverse_enabled.store(false, Ordering::Release);
            return;
        };
        let active = state.transition_opt_in(enabled, clock);
        self.reverse_enabled.store(active, Ordering::Release);
    }
    pub fn bind_reverse_window(&self, id: u64, opened: u64) {
        if id == 0 {
            return;
        }
        let Ok(mut state) = self.reverse.lock() else {
            return;
        };
        state.bind_window_at(id, opened, clock);
    }
    pub fn take_reverse_request(&self, id: u64, recording: bool) -> Option<WatchRequest> {
        if !self.reverse_enabled.load(Ordering::Acquire) {
            return None;
        }
        let row = self.inner.try_lock().ok()?;
        let mut state = self.reverse.try_lock().ok()?;
        let window = state
            .window
            .filter(|w| w.id == id && row.opened == Some(w.opened))?;
        if self.blind_barrier.load(Ordering::Acquire) {
            return None;
        }
        let now = state.now(&row, recording)?;
        let seq = state.next_seq()?;
        let plan = state.queued.take()?;
        let coordinates = super::request_view::coordinates(plan.page())?;
        let ticket = state.next_ticket.checked_add(1)?;
        state.retain_display_receipt(&row);
        let current_seq = (now.visible_page.as_ref() == Some(plan.page()))
            .then_some(now.visible_page_seq)
            .flatten();
        let action = state.state.take_action(plan.request_id(), &now, seq)?;
        state.next_ticket = ticket;
        state.taken = Some((window, ticket, action, current_seq));
        Some(WatchRequest {
            ticket,
            coordinates,
        })
    }
    pub fn reject_reverse_request(&self, id: u64, ticket: u64, code: u8, recording: bool) -> bool {
        let Some(code) = Code::from_u8(code) else {
            return false;
        };
        if !self.reverse_enabled.load(Ordering::Acquire) {
            return false;
        }
        let Ok(row) = self.inner.try_lock() else {
            return false;
        };
        let Ok(mut state) = self.reverse.try_lock() else {
            return false;
        };
        let Some((window, held, _, _)) = state.taken.as_ref() else {
            return false;
        };
        if window.id != id
            || *held != ticket
            || state.window != Some(*window)
            || row.opened != Some(window.opened)
        {
            return false;
        }
        let Some(now) = state.now(&row, recording) else {
            return false;
        };
        let Some(seq) = state.next_seq() else {
            return false;
        };
        if code == Code::Applied
            && state
                .taken
                .as_ref()
                .is_none_or(|(_, _, action, _)| now.visible_page.as_ref() != Some(action.page()))
        {
            return false;
        }
        let (_, _, action, _) = state.taken.take().unwrap();
        state.retain_display_receipt(&row);
        if code == Code::Applied {
            state.state.confirm_current(action, &now)
        } else {
            state.state.reject_action(action, code, seq)
        }
    }
    pub fn finish_reverse_request(
        &self,
        id: u64,
        ticket: u64,
        opened: u64,
        touched: u64,
        readback: WatchView,
        recording: bool,
    ) -> bool {
        if !self.reverse_enabled.load(Ordering::Acquire)
            || self.blind_barrier.load(Ordering::Acquire)
        {
            return false;
        }
        let Ok(mut row) = self.inner.try_lock() else {
            return false;
        };
        let Ok(mut state) = self.reverse.try_lock() else {
            return false;
        };
        let Some((window, held, action, _)) = state.taken.as_ref() else {
            return false;
        };
        let window = *window;
        let readback_touched = (touched != 0).then_some(touched);
        if window.id != id
            || *held != ticket
            || state.window != Some(window)
            || opened != window.opened
            || row.opened != Some(opened)
            || opened == 0
            || readback_touched != row.touched
            || readback_touched.is_some_and(|t| t < opened)
            || &readback.request_page() != action.page()
            || row.view == Some(readback)
        {
            return false;
        }
        let Some(mut now) = state.now(&row, recording) else {
            return false;
        };
        if now.conditions.blind
            || now.conditions.offline
            || now.conditions.record
            || now.user_touch_mono_ms.is_some()
        {
            return false;
        }
        let Some(old) = now.visible_page.replace(readback.request_page()) else {
            return false;
        };
        let Some(seq) = state.next_seq() else {
            return false;
        };
        let target = now.target.clone();
        let Some(new) = now.visible_page.clone() else {
            return false;
        };
        let (_, _, action, _) = state.taken.take().unwrap();
        let Some(cause) = state.state.finish(
            action,
            &now,
            Some(Observation {
                target: target.clone(),
                editor_generation: window.generation,
                old,
                new,
            }),
            seq,
        ) else {
            return false;
        };
        let _local_edit = self.local_view_edits.begin();
        let row = Arc::make_mut(&mut row);
        row.view = Some(readback);
        row.touched = readback_touched;
        row.request_window = Some(window);
        row.request_owner = Some(target);
        row.cause = super::Cause::Request(
            cause.as_bytes()[8..]
                .try_into()
                .expect("canonical fixed request ID"),
        );
        true
    }
}

#[cfg(test)]
#[test]
fn watch_local_activation_only_changes_on_a_new_opt_in() {
    let mut state = Reverse::default();
    let first = Clock {
        wall_ms: 10_000,
        mono_ms: 8_000,
    };
    let second = Clock {
        wall_ms: 10_100,
        mono_ms: 8_100,
    };
    assert_eq!(state.enabled_since, None);
    assert!(!state.transition_opt_in(true, || None));
    assert!(state.transition_opt_in(true, || Some(first)));
    assert!(state.transition_opt_in(true, || panic!("steady tick is not a new opt-in")));
    assert_eq!(state.enabled_since, Some(first));
    state.wire_seq = 9;
    assert!(!state.transition_opt_in(false, || panic!("OFF does not need a clock")));
    assert_eq!(state.enabled_since, None);
    assert_eq!(state.wire_seq, 0);
    assert!(state.acks().is_empty());
    assert!(state.transition_opt_in(true, || Some(second)));
    assert_eq!(state.enabled_since, Some(second));
}

#[cfg(test)]
#[path = "reverse_clock_tests.rs"]
mod clock_tests;

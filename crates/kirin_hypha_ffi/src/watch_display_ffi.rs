use super::*;

/// One complete producer-owned Session observation, independent of editor polling and Record.
/// # Safety
/// `handle` must be null or live; `out` must be null or writable for one KirinWatchDisplay.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_meter_display(
    handle: *mut KirinHyphaEngine,
    out: *mut KirinWatchDisplay,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() || out.is_null() {
            return false;
        }
        let Some(snapshot) = (unsafe { &*handle }).poll_meter_session() else {
            return false;
        };
        unsafe {
            *out = KirinWatchDisplay {
                current: to_c_result(&snapshot.current),
                maximum: to_c_result(&snapshot.maximum),
            };
        }
        true
    }))
    .unwrap_or(false)
}

impl KirinHyphaEngine {
    pub fn poll_watch_display(&self, playing: bool) -> Option<(MeasureResult, MeasureResult)> {
        let raw = self.poll_result()?;
        let pass_id = self.watch_playback_pass_id.load(Ordering::Acquire);
        let maximum = self.watch_max.try_lock().ok()?.update(
            &raw,
            playing,
            pass_id,
            self.record_sm.is_recording(),
        );
        Some((raw, maximum))
    }
}

/// Current Watch values and current-playback-pass maxima from one Rust
/// snapshot. UI thread only.
///
/// # Safety
/// `handle` must be null or a live pointer returned by [`kirin_hypha_create`].
/// `out` must be null or point to writable storage for one [`KirinWatchDisplay`].
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_watch_display(
    handle: *mut KirinHyphaEngine,
    playing: bool,
    out: *mut KirinWatchDisplay,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() || out.is_null() {
            return false;
        }
        let Some((current, maximum)) = (unsafe { &*handle }).poll_watch_display(playing) else {
            return false;
        };
        unsafe {
            *out = KirinWatchDisplay {
                current: to_c_result(&current),
                maximum: to_c_result(&maximum),
            };
        }
        true
    }))
    .unwrap_or(false)
}

/// Message-thread only. Copies up to the stated number of UTF-8 bytes from the caller.
/// Missing, non-UTF-8 or out-of-range input clears any existing name. No data is returned or logged.
///
/// # Safety
/// The engine pointer must be null or live and serialized against destruction. If the byte
/// pointer is non-null with length 1..=4096 it must point to that many readable bytes.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_track(
    handle: *mut KirinHyphaEngine,
    bytes: *const u8,
    len: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let name = if !bytes.is_null() && (1..=4096).contains(&len) {
            std::str::from_utf8(unsafe { std::slice::from_raw_parts(bytes, len) }).ok()
        } else {
            None
        };
        engine.watch_share.set_name(name);
    }));
}

/// Non-audio thread only. Publishes the local instance's measurement preference.
/// 0 or unknown clears the optional facet; 1 is track; 2 is 2mix.
///
/// # Safety
/// The engine pointer must be null or live and serialized against destruction.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_measurement(
    handle: *mut KirinHyphaEngine,
    code: u8,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(engine) = unsafe { handle.as_ref() } {
            engine
                .watch_share
                .set_measurement(kirin_measure::watch_link::Measurement::from_code(code));
        }
    }));
}

/// Non-audio producer only. A zero revision or unsupported code retires the optional field.
///
/// # Safety
/// The engine must be null or live and serialized against destruction. If non-null
/// and len is 1..=320, label must cover that many readable bytes for this call.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_reference_lu(
    handle: *mut KirinHyphaEngine,
    window: u8,
    zero: u8,
    delta_lu: f64,
    zero_lufs: f64,
    revision: u64,
    label: *const u8,
    len: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        use kirin_measure::watch_link::{ReferenceLu, ReferenceLuWindow, ReferenceLuZero};
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let sample = (|| {
            let window = match window {
                0 => ReferenceLuWindow::Momentary,
                1 => ReferenceLuWindow::ShortTerm,
                2 => ReferenceLuWindow::Integrated,
                _ => return None,
            };
            let zero = match zero {
                0 => ReferenceLuZero::NoSong,
                1 => ReferenceLuZero::NoValue,
                2 => ReferenceLuZero::Ready,
                _ => return None,
            };
            let name = if len == 0 {
                ""
            } else if !label.is_null() && len <= 320 {
                std::str::from_utf8(unsafe { std::slice::from_raw_parts(label, len) }).ok()?
            } else {
                return None;
            };
            ReferenceLu::new(window, zero, delta_lu, zero_lufs, revision, name)
        })();
        engine.watch_share.set_reference_lu(sample);
    }));
}

/// Non-audio, local C-view facts only.
///
/// # Safety
/// The handle is serialized against retirement; non-null values with len 37
/// point to 37 aligned, readable doubles.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_reference_compare(
    handle: *mut KirinHyphaEngine,
    revision: u64,
    scope: u8,
    level: u8,
    values: *const f64,
    len: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let value = if revision != 0 && !values.is_null() && len == 37 {
            let input = unsafe { &*values.cast::<[f64; 37]>() };
            kirin_measure::watch_link::ReferenceCompare::new(revision, scope, level, input)
        } else {
            None
        };
        engine.watch_share.set_reference_compare(value);
    }));
}

/// Message-thread only. A zero time means closed; unsupported tuples carry no view.
///
/// # Safety
/// The engine pointer must be null or live and serialized against destruction.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_view(
    handle: *mut KirinHyphaEngine,
    opened_ms: u64,
    domain: u8,
    page: u8,
    target: u8,
    range: u8,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let opened = (opened_ms != 0).then_some(opened_ms);
        engine.watch_share.set_window(
            opened,
            kirin_measure::watch_link::WatchView::from_codes(domain, page, target, range),
        );
    }));
}

/// Message-thread only; cause is explicitly local or non-following, never a request.
/// # Safety
/// The engine pointer must be null or live and serialized against destruction.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_link_window(
    handle: *mut KirinHyphaEngine,
    opened_ms: u64,
    touched_ms: u64,
    domain: u8,
    page: u8,
    target: u8,
    range: u8,
    cause: u8,
    blind: u8,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        use kirin_measure::watch_link::{Cause, WatchView};
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        engine.watch_share.set_link_window(
            (opened_ms != 0).then_some(opened_ms),
            (touched_ms != 0).then_some(touched_ms),
            WatchView::from_codes(domain, page, target, range),
            match cause {
                1 => Cause::User,
                2 => Cause::Restore,
                _ => Cause::Host,
            },
            blind != 0,
        );
    }));
}

/// Fixed-width version-one ephemeral ticket; all reserved bytes are zero.
#[repr(C)]
pub struct KirinWatchRequest {
    ticket: u64,
    domain: u8,
    page: u8,
    target: u8,
    time_range: u8,
    reserved: [u8; 4],
}

// All reverse entry points are message-thread only. No entry point reads files.
// Safety: the local shell's noncapturing callback must be valid for the handle's lifetime
// and safe to call from its existing non-audio Watch writer. Null leaves approval unproven.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_bind_shared_permission(
    handle: *mut KirinHyphaEngine,
    read: Option<extern "C" fn() -> u8>,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let (Some(engine), Some(read)) = (unsafe { handle.as_ref() }, read) {
            engine.watch_share.bind_shared_reverse_permission(read);
        }
    }));
}

// Safety: the handle is null or valid and serialized against destruction.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_accepts(handle: *mut KirinHyphaEngine, on: u8) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(engine) = unsafe { handle.as_ref() } {
            engine
                .watch_share
                .set_reverse_accepts(on == 1 && engine.current_license() == License::Os);
        }
    }));
}

#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_bind_request_window(
    handle: *mut KirinHyphaEngine,
    window_id: u64,
    opened_ms: u64,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(engine) = unsafe { handle.as_ref() } {
            engine.watch_share.bind_reverse_window(window_id, opened_ms);
        }
    }));
}

// Safety: in addition to the handle, out is null or writable for one ticket.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_take_request(
    handle: *mut KirinHyphaEngine,
    window_id: u64,
    out: *mut KirinWatchRequest,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return 0;
        };
        if out.is_null() || engine.current_license() != License::Os {
            return 0;
        }
        let Some(result) = engine
            .watch_share
            .take_reverse_request(window_id, engine.record_sm.is_recording())
        else {
            return 0;
        };
        let [domain, page, target, time_range] = result.coordinates;
        unsafe {
            out.write(KirinWatchRequest {
                ticket: result.ticket,
                domain,
                page,
                target,
                time_range,
                reserved: [0; 4],
            })
        };
        1
    }))
    .unwrap_or(0)
}

#[cfg(any(target_os = "macos", test))]
fn confirm_with_idle_keep(
    engine: &KirinHyphaEngine,
    confirm: impl FnOnce() -> kirin_measure::watch_link::CurrentAck,
) -> kirin_measure::watch_link::CurrentAck {
    use kirin_measure::watch_link::CurrentAck;
    // Keep/Stop cannot start while confirming. Unavailable or not already Idle
    // is terminal: no waiting, phase retirement, or extra retry reason here.
    let Ok(_keep) = engine.keep_control.try_lock() else {
        return CurrentAck::Terminal;
    };
    if engine.keep_phase.load(Ordering::Acquire) != KIRIN_KEEP_PHASE_IDLE
        || engine.record_sm.is_recording()
    {
        return CurrentAck::Terminal;
    }
    confirm()
}

// Linked only into the shipping macOS image; that image localizes this symbol.
#[cfg(target_os = "macos")]
#[no_mangle]
unsafe extern "C" fn kirin_hypha_private_confirm_current_watch(
    handle: *mut KirinHyphaEngine,
    window_id: u64,
    ticket: u64,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        use kirin_measure::watch_link::CurrentAck;
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return CurrentAck::Terminal as u8;
        };
        if engine.current_license() != License::Os {
            return CurrentAck::Terminal as u8;
        }
        confirm_with_idle_keep(engine, || {
            engine.watch_share.confirm_current_reverse_request(
                window_id,
                ticket,
                engine.record_sm.is_recording(),
            )
        }) as u8
    }))
    .unwrap_or(kirin_measure::watch_link::CurrentAck::Terminal as u8)
}

#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_ack_request(
    handle: *mut KirinHyphaEngine,
    window_id: u64,
    ticket: u64,
    code: u8,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return 0;
        };
        if engine.current_license() != License::Os {
            return 0;
        }
        u8::from(engine.watch_share.reject_reverse_request(
            window_id,
            ticket,
            code,
            engine.record_sm.is_recording(),
        ))
    }))
    .unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_applied_request(
    handle: *mut KirinHyphaEngine,
    window_id: u64,
    ticket: u64,
    opened_ms: u64,
    touched_ms: u64,
    domain: u8,
    page: u8,
    target: u8,
    range: u8,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return 0;
        };
        if engine.current_license() != License::Os
            || engine.record_take_tracker.watch_block_is_offline()
        {
            return 0;
        }
        let Some(view) =
            kirin_measure::watch_link::WatchView::from_codes(domain, page, target, range)
        else {
            return 0;
        };
        u8::from(engine.watch_share.finish_reverse_request(
            window_id,
            ticket,
            opened_ms,
            touched_ms,
            view,
            engine.record_sm.is_recording(),
        ))
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod reverse_abi_tests {
    use super::*;

    #[test]
    fn private_current_watch_does_not_wait_for_or_retire_keep() {
        use kirin_measure::watch_link::CurrentAck;
        use std::sync::TryLockError;

        let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        let never = || panic!("must not run confirmation without authoritative Idle");
        {
            let _keep = engine.keep_control.lock().unwrap();
            assert_eq!(confirm_with_idle_keep(&engine, never), CurrentAck::Terminal);
        }
        engine
            .keep_phase
            .store(KIRIN_KEEP_PHASE_PREPARING, Ordering::Release);
        assert_eq!(confirm_with_idle_keep(&engine, never), CurrentAck::Terminal);
        assert!(engine.record_sm.try_enter_record(License::Os).is_ok());
        engine
            .keep_phase
            .store(KIRIN_KEEP_PHASE_IDLE, Ordering::Release);
        assert_eq!(confirm_with_idle_keep(&engine, never), CurrentAck::Terminal);
        let generation = engine.record_sm.generation();
        engine.record_sm.exit_record();
        engine
            .keep_record_generation
            .store(generation, Ordering::Release);
        engine
            .keep_phase
            .store(KIRIN_KEEP_PHASE_ARMED, Ordering::Release);
        assert_eq!(confirm_with_idle_keep(&engine, never), CurrentAck::Terminal);
        assert_eq!(
            engine.keep_phase.load(Ordering::Acquire),
            KIRIN_KEEP_PHASE_ARMED
        );
        assert_eq!(
            engine.keep_record_generation.load(Ordering::Acquire),
            generation
        );

        assert_eq!(engine.keep_phase(), KIRIN_KEEP_PHASE_IDLE); // Ordinary maintenance only.
        assert_eq!(
            confirm_with_idle_keep(&engine, || {
                assert!(matches!(
                    engine.keep_control.try_lock(),
                    Err(TryLockError::WouldBlock)
                ));
                CurrentAck::Confirmed
            }),
            CurrentAck::Confirmed
        );
        assert!(engine.keep_control.try_lock().is_ok());
    }

    #[test]
    fn null_reverse_watch_abi_does_not_return_or_touch_a_ticket() {
        let h = std::ptr::null_mut();
        let mut ticket = KirinWatchRequest {
            ticket: 99,
            domain: 1,
            page: 1,
            target: 2,
            time_range: 0,
            reserved: [9; 4],
        };
        assert_eq!(std::mem::size_of::<KirinWatchRequest>(), 16);
        unsafe {
            kirin_hypha_watch_set_accepts(h, 1);
            kirin_hypha_watch_bind_request_window(h, 9, 1);
            assert_eq!(kirin_hypha_watch_take_request(h, 9, &mut ticket), 0);
            assert_eq!(kirin_hypha_watch_ack_request(h, 9, 99, 0), 0);
            assert_eq!(
                kirin_hypha_watch_applied_request(h, 9, 99, 1, 1, 1, 1, 1, 0),
                0
            );
        }
        assert_eq!(ticket.ticket, 99);
        assert_eq!(ticket.reserved, [9; 4]);
    }
}

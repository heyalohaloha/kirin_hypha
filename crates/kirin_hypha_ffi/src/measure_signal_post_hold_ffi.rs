// Included by measure_signal_post_hold.rs: the endpoint hold as C++ calls it.
/// POST registry control thread only: PRE of exactly this run has stopped for
/// good. No PCM and no new measurement authority; asking again is harmless.
#[no_mangle]
pub extern "C" fn kirin_hypha_post_hold_prove_pre_gone(run: u64) -> u8 {
    std::panic::catch_unwind(|| u8::from(process().prove(run))).unwrap_or(0)
}

#[no_mangle]
pub extern "C" fn kirin_hypha_post_hold_create(now_ns: u64) -> *mut KirinPostHold {
    std::panic::catch_unwind(|| {
        Box::into_raw(Box::new(KirinPostHold::with_guard(process(), now_ns)))
    })
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// From `create`, after every callback borrower has quiesced.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_destroy(hold: *mut KirinPostHold, now_ns: u64) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !hold.is_null() {
            unsafe { Box::from_raw(hold) }.gone_at(now_ns);
        }
    }));
}

/// # Safety
/// `hold` is live; the start of one serial POST callback, before its command.
/// `frames` is 0 if this callback has no output, also without a channel: then
/// nothing changes. Returns 1 if the command of this run has to end there.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_starts_block(
    hold: *const KirinPostHold,
    now_ns: u64,
    playing: u8,
    frames: u32,
    action: u64,
    run: u64,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let block = Block {
            now_ns,
            playing: playing != 0,
            rate: 0,
            frames,
            peak: f32::NAN,
            rising: false,
            muted: false,
            release: 0,
            action,
            take: run,
        };
        u8::from(unsafe { hold.as_ref() }.is_some_and(|hold| hold.starts_block(&block)))
    }))
    .unwrap_or(0)
}

/// # Safety
/// `hold` is live; one serial POST callback with an output. `peak` is that of
/// the original input, NaN if there is none to read; `rising` says that an
/// earlier return is not up to the full level yet. Returns 1 to clear this
/// block, and 2 to pass it rising from zero.
#[allow(clippy::too_many_arguments)]
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_block(
    hold: *const KirinPostHold,
    now_ns: u64,
    playing: u8,
    rate: u32,
    frames: u32,
    peak: f32,
    rising: u8,
    muted: u8,
    release: u32,
    action: u64,
    run: u64,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(hold) = (unsafe { hold.as_ref() }) else {
            return 0;
        };
        let verdict = hold.observe(&Block {
            now_ns,
            playing: playing != 0,
            // 0 is an unknown rate; a lower one than any host uses is not faster.
            rate: if rate == 0 { 0 } else { rate.max(8_000) },
            frames,
            peak,
            rising: rising != 0,
            muted: muted != 0,
            release,
            action,
            take: run,
        });
        match verdict {
            Verdict::Pass => 0,
            Verdict::Clear => 1,
            Verdict::Rise => 2,
        }
    }))
    .unwrap_or(1)
}

/// # Safety
/// `hold` is live. Message thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_end_bridge(hold: *const KirinPostHold) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(hold) = unsafe { hold.as_ref() } {
            hold.end_bridge();
        }
    }));
}

/// # Safety
/// `hold` is live. Message thread. What a press made now can mean: ask before
/// anything else is done about it.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_note_seen(hold: *const KirinPostHold) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(hold) = unsafe { hold.as_ref() } {
            hold.note_seen();
        }
    }));
}

/// # Safety
/// `hold` is live. Message thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_release(hold: *const KirinPostHold) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        u8::from(unsafe { hold.as_ref() }.is_some_and(|hold| hold.press()))
    }))
    .unwrap_or(0)
}

/// # Safety
/// `hold` is live. Message thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_post_hold_inherited(hold: *const KirinPostHold) -> u32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { hold.as_ref() }.map_or(0, KirinPostHold::inherited)
    }))
    .unwrap_or(0)
}

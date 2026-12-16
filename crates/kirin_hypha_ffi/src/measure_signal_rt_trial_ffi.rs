//! Non-RT bridge. There is deliberately no C factory from unaudited host facts.
use super::{
    KirinSignalPostRt, KirinSignalPreRt, PreparedSignalPre, SignalTrialControl, SignalTrialParts,
};
use std::{
    ptr::{self, NonNull},
    time::{Duration, Instant},
};

pub struct KirinSignalTrialOwner {
    pub(super) control: SignalTrialControl,
    pre: NonNull<KirinSignalPreRt>,
    post: NonNull<KirinSignalPostRt>,
    returned_pre: Option<Box<PreparedSignalPre>>,
    pre_reclaimed: bool,
    post_reclaimed: bool,
    pub(super) product: Option<super::product::ProductCapture>,
}

impl KirinSignalTrialOwner {
    /// Actual native processors borrow the two port allocations. Their
    /// publication must quiesce before the owner can be destroyed.
    pub fn from_prepared(prepared: SignalTrialParts) -> Box<Self> {
        Box::new(Self {
            control: prepared.control,
            pre: NonNull::from(Box::leak(prepared.pre_audio)),
            post: NonNull::from(Box::leak(prepared.post_audio)),
            returned_pre: None,
            pre_reclaimed: false,
            post_reclaimed: false,
            product: None,
        })
    }

    pub fn take_returned_pre(&mut self) -> Option<Box<PreparedSignalPre>> {
        self.returned_pre.take()
    }

    fn service(&mut self) {
        if let Some(capture) = &mut self.product {
            capture.poll_continuation(&mut self.control);
            if !capture.poll() {
                self.control.stop();
            }
        }
        self.control.service_real_mute();
        if !self.pre_reclaimed {
            self.returned_pre = self.control.reclaim_pre();
            self.pre_reclaimed = self.returned_pre.is_some();
        }
        if let (Some(capture), Some(pre)) = (&mut self.product, &mut self.returned_pre) {
            capture.resolve(pre, &self.control.post_control);
        }
        if self.post_reclaimed {
            return;
        }
        if let Some(post) = self.control.reclaim_post() {
            self.post_reclaimed = true;
            if let (Some(product), Some(pre)) = (&mut self.product, &self.returned_pre) {
                product.read_reference(pre, &post);
            }
            if !self.pre_reclaimed {
                // An unusable POST before Start must also retire its PRE.
                self.control.stop();
            }
        }
    }
}

impl Drop for KirinSignalTrialOwner {
    fn drop(&mut self) {
        self.control.stop();
        // The native scoped lifetime guarantees no live callback borrower.
        unsafe {
            drop(Box::from_raw(self.pre.as_ptr()));
            drop(Box::from_raw(self.post.as_ptr()));
        }
    }
}

/// # Safety
/// The published C++ PRE/POST borrowers have been quiesced. One non-RT owner.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_destroy(owner: *mut KirinSignalTrialOwner) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !owner.is_null() {
            drop(unsafe { Box::from_raw(owner) });
        }
    }));
}

/// # Safety
/// Borrow only from a live owner. The processor pins its lifetime off RT.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_pre(
    owner: *const KirinSignalTrialOwner,
) -> *mut KirinSignalPreRt {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { owner.as_ref() }.map_or(ptr::null_mut(), |owner| owner.pre.as_ptr())
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// Borrow only from a live owner. The processor pins its lifetime off RT.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_post(
    owner: *const KirinSignalTrialOwner,
) -> *mut KirinSignalPostRt {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { owner.as_ref() }.map_or(ptr::null_mut(), |owner| owner.post.as_ptr())
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// One native control thread accesses this live owner (not the Audio Thread).
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_service(owner: *mut KirinSignalTrialOwner) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(owner) = unsafe { owner.as_mut() } {
            owner.service();
        }
    }));
}

/// # Safety
/// One native control thread accesses this live owner after callback returns.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_reclaimed(
    owner: *const KirinSignalTrialOwner,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        u8::from(
            unsafe { owner.as_ref() }
                .is_some_and(|owner| owner.pre_reclaimed && owner.post_reclaimed),
        )
    }))
    .unwrap_or(0)
}

/// # Safety
/// One native control thread accesses this live owner.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_ready(owner: *const KirinSignalTrialOwner) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        u8::from(unsafe { owner.as_ref() }.is_some_and(|owner| owner.control.ready_to_press()))
    }))
    .unwrap_or(0)
}

/// # Safety
/// One native control thread, explicit user action on this live owner only.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_start(
    owner: *mut KirinSignalTrialOwner,
    sequence: u64,
    deadline_ms: u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !(1..=2000).contains(&deadline_ms) {
            return 0;
        }
        u8::from(unsafe { owner.as_mut() }.is_some_and(|owner| {
            if !owner.control.on_user_start(
                sequence,
                Instant::now() + Duration::from_millis(u64::from(deadline_ms)),
            ) {
                return false;
            }
            if owner
                .product
                .as_mut()
                .is_some_and(|p| !p.bind_explicit(sequence))
            {
                owner.control.stop();
                return false;
            }
            true
        }))
    }))
    .unwrap_or(0)
}

/// # Safety
/// One native control thread, passes a live owner. Does not unmute.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_stop(owner: *mut KirinSignalTrialOwner) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(owner) = unsafe { owner.as_mut() } {
            owner.control.stop();
        }
    }));
}

/// # Safety
/// One native control thread. A user release request, not a release proof.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_trial_release_tail(
    owner: *const KirinSignalTrialOwner,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        u8::from(
            unsafe { owner.as_ref() }
                .is_some_and(|owner| owner.control.request_explicit_quiet_release()),
        )
    }))
    .unwrap_or(0)
}

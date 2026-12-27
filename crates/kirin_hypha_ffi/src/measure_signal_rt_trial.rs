//! Non-RT ownership of one real trial. The C++ processors use borrowed audio
//! halves only and must return them before the control owner is destroyed.
use super::{
    native::{KirinSignalPostRt, KirinSignalPreRt},
    post::{PreparedSignalPost, SignalPostStopControl},
    pre::{PreparedSignalPre, SignalExplicitPress, SignalPreStartControl},
    prepare, SignalControlPort,
};
use crate::measure_display_ffi::post_capture::PostIngress;
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat},
        ProbeMuteRelay, ProbeRunBinding,
    },
    measure_probe_signal::ProbeTable,
    measure_probe_stages::ProbeStages,
};
use std::{num::NonZeroU64, sync::Arc, time::Instant};

pub struct SignalTrialParts {
    pub control: SignalTrialControl,
    pub pre_audio: Box<KirinSignalPreRt>,
    pub post_audio: Box<KirinSignalPostRt>,
}

pub struct SignalTrialControl {
    binding: ProbeRunBinding,
    generation: NonZeroU64,
    relay: Arc<ProbeMuteRelay>,
    pre_port: SignalControlPort<PreparedSignalPre>,
    post_port: SignalControlPort<PreparedSignalPost>,
    pre_start: SignalPreStartControl,
    post_control: SignalPostStopControl,
    pending_press: Option<(SignalExplicitPress, Instant)>,
    stopped: bool,
    end_cause: u8, // the first reason Rust ended this take; 0 if it did not
}

impl SignalTrialParts {
    /// All allocations are off the Audio Thread. Both roles share the same
    /// admission and one physical output receipt channel, not two callbacks'
    /// guesses about the same host. Unknown/unproven hosts have no admission.
    #[allow(clippy::too_many_arguments)] // Each admission part is moved in once.
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        binding: ProbeRunBinding,
        generation: NonZeroU64,
        pre_format: ProbeCallbackFormat,
        post_format: ProbeCallbackFormat,
        stages: ProbeStages,
        reference: Arc<ProbeTable>,
        ingress: PostIngress,
    ) -> Option<Self> {
        if pre_format.format != post_format.format {
            return None;
        }
        let relay = Arc::new(ProbeMuteRelay::new(
            &admission,
            binding,
            pre_format.format.rate_hz,
        )?);
        let (pre_payload, pre_start) = PreparedSignalPre::prepare(
            Arc::clone(&admission),
            pre_format,
            stages,
            binding,
            Arc::clone(&relay),
            reference,
        )?;
        let (post_payload, post_control) = PreparedSignalPost::prepare(
            admission,
            binding,
            post_format,
            Arc::clone(&relay),
            ingress,
        )?;
        let (mut pre_port, pre_audio) = prepare();
        let (mut post_port, post_audio) = prepare();
        pre_port.offer(generation, Box::new(pre_payload)).ok()?;
        post_port.offer(generation, Box::new(post_payload)).ok()?;
        Some(Self {
            control: SignalTrialControl {
                binding,
                generation,
                relay,
                pre_port,
                post_port,
                pre_start,
                post_control,
                pending_press: None,
                stopped: false,
                end_cause: 0,
            },
            pre_audio: Box::new(KirinSignalPreRt(pre_audio)),
            post_audio: Box::new(KirinSignalPostRt {
                port: post_audio,
                binding,
                released: 0,
            }),
        })
    }
}

impl KirinSignalTrialOwner {
    #[allow(clippy::too_many_arguments)] // Mirrors the flat C ABI receipt fields one-to-one.
    pub(super) fn note_native_pre_end(
        &mut self,
        plan: u64,
        preparation: u64,
        pair: u64,
        run: u64,
        clock: u64,
        epoch: u64,
        end: i64,
    ) {
        let route = self.control.binding.trial().route;
        if self.product.is_some()
            && route.plan == plan
            && route.prepare_epoch == preparation
            && route.exact_pair == pair
            && run != 0
            && clock != 0
            && epoch == preparation
            && end > 0
        {
            self.control
                .post_control
                .note_native_pre_end(clock, epoch, end);
        }
    }
}

impl SignalTrialControl {
    pub fn ready_to_press(&self) -> bool {
        !self.stopped && self.pre_start.ready_to_press()
    }

    /// One explicit UI action arms POST first. A later render-phase report
    /// cannot create an action of its own.
    pub fn on_user_start(&mut self, sequence: u64, expires_at: Instant) -> bool {
        self.arm_command(sequence, expires_at)
    }

    // Only the product owner can supply a consumed, bound, single-use
    // continuation. It cannot create a fresh press for the next route.
    fn arm_from_permit(&mut self, press: NonZeroU64, expires_at: Instant) -> bool {
        self.arm_command(press.get(), expires_at)
    }

    fn arm_command(&mut self, sequence: u64, expires_at: Instant) -> bool {
        if !self.ready_to_press() || self.pending_press.is_some() || expires_at <= Instant::now() {
            return false;
        }
        let Some(press) = self.pre_start.authorize_user_press(sequence) else {
            return false;
        };
        if !self.post_control.request_capture(&press) {
            return false;
        }
        self.pending_press = Some((press, expires_at));
        true
    }

    /// `known`: every POST created from now on knows of this mute. PRE's own
    /// evidence of it can be there a moment earlier, inside the same callback.
    pub fn service_real_mute(&mut self, known: bool) {
        let Some((_, expires_at)) = self.pending_press.as_ref() else {
            return;
        };
        if self.stopped || Instant::now() >= *expires_at || !self.pre_start.ready_to_press() {
            let why = if Instant::now() >= *expires_at {
                end_cause::START_EXPIRED
            } else {
                end_cause::PRE_REJECTED
            };
            self.fail(why);
            return;
        }
        if !known || self.relay.observed_by_pre(self.binding).is_none() {
            return;
        }
        if let Some((press, _)) = self.pending_press.take() {
            if !self.pre_start.request_start(&press) {
                self.fail(end_cause::PRE_REJECTED);
            }
        }
    }

    /// The user's Stop. A run already withdrawn for another reason stays so.
    /// Keeps the first reason. A take already stopped from outside has its own.
    fn note_end(&mut self, why: u8) {
        if !self.stopped && self.end_cause == 0 {
            self.end_cause = why;
        }
    }

    fn fail(&mut self, why: u8) {
        self.note_end(why);
        self.stop();
    }

    pub fn end_cause(&self) -> u8 {
        self.end_cause
    }

    pub fn pre_has_stopped(&self) -> bool {
        self.post_control.pre_has_stopped()
    }

    pub fn stop_by_user(&mut self) {
        self.stop();
    }

    /// PRE revocation and cancelled capture do not release the POST tail.
    pub fn stop(&mut self) {
        self.pending_press = None;
        // Service can repeat stop while draining this very same owner.
        // Only the transition cancels a press made before that Stop.
        if !self.stopped {
            self.post_control.forget_release();
        }
        self.stopped = true;
        self.pre_port.revoke(self.generation);
        self.post_port.revoke(self.generation);
    }

    pub fn reclaim_pre(&mut self) -> Option<Box<PreparedSignalPre>> {
        let (generation, mut pre) = self.pre_port.reclaim()?;
        if generation != self.generation {
            return None;
        }
        if let Some(stopped) = pre.take_stop_receipt() {
            let _ = self.post_control.note_pre_stopped(stopped);
        }
        Some(pre)
    }

    pub fn request_explicit_quiet_release(&self) -> bool {
        self.post_control.request_quiet_release()
    }

    pub fn may_release(&self) -> bool {
        self.post_control.may_release(self.stopped)
    }

    pub fn reclaim_post(&mut self) -> Option<Box<PreparedSignalPost>> {
        let (generation, post) = self.post_port.reclaim()?;
        (generation == self.generation).then_some(post)
    }
}

#[path = "measure_signal_end_cause.rs"]
mod end_cause;

#[path = "measure_signal_product.rs"]
mod product;

#[path = "measure_signal_rt_trial_ffi.rs"]
pub(super) mod native;
pub use native::KirinSignalTrialOwner;

#[cfg(feature = "u07q")]
#[path = "measure_u07q.rs"]
pub(super) mod u07q;

// Link-time contract for production JUCE modules, including external archives.
#[cfg(not(feature = "u07q"))]
#[no_mangle]
pub extern "C" fn kirin_hypha_product_signal_boundary_v1() {
    let _ = std::panic::catch_unwind(|| ());
}

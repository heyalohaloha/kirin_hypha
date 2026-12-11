//! Detached M01b boundary, not connected to the shipping callback.
//! This transports accepted POST PCM only. It never authorizes a host, changes
//! samples, or creates an independent path into MeasureCompletion.
use std::{
    num::NonZeroU64,
    sync::{
        atomic::{AtomicBool, AtomicI64, AtomicU64, AtomicU8, Ordering},
        Arc,
    },
    time::Instant,
};

use super::ProbeRunBinding;
use kirin_measure::{
    measure_probe_gate::{ProbeRenderClock, Route},
    measure_probe_post_mute::{PostCaptureClear, PostMute, PostOutputReceipt},
    measure_probe_signal::max_capture_frames,
    CaptureClockSource,
};

const OPEN: u8 = 0;
const SEALED: u8 = 1;
const INVALID: u8 = 2;
const RECEIVED: u8 = 3;
const MAX_CALLBACK_FRAMES: usize = 4096;
const BUFFERED_CALLBACKS: usize = 8;

pub(super) struct PostRepeatLease {
    phase: AtomicU8,
    owner_live: Arc<AtomicBool>,
    deadline: Instant,
    callback_watermark_ns: Arc<AtomicU64>,
    clock_start: AtomicI64,
    clock_end: AtomicI64,
    clock_id: AtomicU64,
    clock_epoch: AtomicU64,
    clock_source: AtomicU8,
}

pub(super) enum RepeatProgress {
    Active,
    Ended { complete: bool },
}

impl PostRepeatLease {
    // Non-RT only: a sealed producer is not yet a worker-received capture.
    fn invalidate_unreceived(&self) {
        let mut phase = self.phase.load(Ordering::Acquire);
        while matches!(phase, OPEN | SEALED) {
            match self.phase.compare_exchange_weak(
                phase,
                INVALID,
                Ordering::AcqRel,
                Ordering::Acquire,
            ) {
                Ok(_) => return,
                Err(observed) => phase = observed,
            }
        }
    }

    fn expire(&self) {
        if !self.owner_live.load(Ordering::Acquire) || Instant::now() >= self.deadline {
            self.invalidate_unreceived();
        }
    }

    pub(super) fn progress(&self) -> RepeatProgress {
        self.expire();
        let phase = self.phase.load(Ordering::Acquire);
        if matches!(phase, OPEN | SEALED) {
            RepeatProgress::Active
        } else {
            RepeatProgress::Ended {
                complete: phase == RECEIVED,
            }
        }
    }
}

pub struct PostIngress {
    binding: ProbeRunBinding,
    tx: rtrb::Producer<f32>,
    state: Arc<PostRepeatLease>,
    channels: usize,
    frame_limit: u64,
    next: u64,
    next_clock: Option<ProbeRenderClock>,
    rate: u32,
}

pub struct PostCaptureReader {
    binding: ProbeRunBinding,
    capture_id: NonZeroU64,
    rx: rtrb::Consumer<f32>,
    state: Arc<PostRepeatLease>,
    expected_samples: usize,
    channels: usize,
    rate: u32,
    samples: Vec<f32>,
    delivered: bool,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PostCaptureHostSpan {
    pub source: CaptureClockSource,
    pub clock_id: u64,
    pub epoch: u64,
    pub start: i64,
    pub end: i64,
}

pub struct FinishedPostCapture {
    binding: ProbeRunBinding,
    owner_live: Arc<AtomicBool>,
    capture_id: NonZeroU64,
    channels: usize,
    rate: u32,
    host_span: PostCaptureHostSpan,
    samples: Vec<f32>,
}

impl FinishedPostCapture {
    pub fn binding(&self) -> ProbeRunBinding {
        self.binding
    }

    pub fn capture_id(&self) -> NonZeroU64 {
        self.capture_id
    }

    /// The worker must split interleaved PCM on this exact observed layout.
    pub fn channels(&self) -> usize {
        self.channels
    }

    pub fn sample_rate_hz(&self) -> u32 {
        self.rate
    }

    /// The sealed interval describes the original host callback grid; no
    /// playback or PRE arrival evidence is implied by this POST observation.
    pub fn host_span(&self) -> Option<PostCaptureHostSpan> {
        self.owner_live
            .load(Ordering::Acquire)
            .then_some(self.host_span)
    }

    /// Reading PCM is conditional on the same owner still being active.
    /// Delivery of a sealed capture is not an independent result lifetime.
    pub fn samples(&self) -> Option<&[f32]> {
        self.owner_live
            .load(Ordering::Acquire)
            .then_some(self.samples.as_slice())
    }
}

pub enum PostCapturePoll {
    Pending,
    Invalid,
    Delivered,
    Ready(FinishedPostCapture),
}

/// Non-RT only, for one exact repeat and its POST processor. Read and write
/// must never share a thread. Retire both halves off the audio thread.
pub(super) fn prepare(
    binding: ProbeRunBinding,
    capture_id: NonZeroU64,
    channels: usize,
    expected_frames: u64,
    rate: u32,
    callback_watermark_ns: Arc<AtomicU64>,
    owner_live: Arc<AtomicBool>,
    deadline: Instant,
) -> Option<(PostIngress, PostCaptureReader, Arc<PostRepeatLease>)> {
    if Instant::now() >= deadline
        || !owner_live.load(Ordering::Acquire)
        || !(1..=2).contains(&channels)
        || !(1..=u64::from(max_capture_frames(rate)?)).contains(&expected_frames)
    {
        return None;
    }
    let expected_samples = usize::try_from(expected_frames)
        .ok()?
        .checked_mul(channels)?;
    let mut samples = Vec::new();
    samples.try_reserve_exact(expected_samples).ok()?;
    let (tx, rx) = rtrb::RingBuffer::new(
        expected_samples.min(MAX_CALLBACK_FRAMES * BUFFERED_CALLBACKS * channels),
    );
    let state = Arc::new(PostRepeatLease {
        phase: AtomicU8::new(OPEN),
        owner_live,
        deadline,
        callback_watermark_ns,
        clock_start: AtomicI64::new(0),
        clock_end: AtomicI64::new(0),
        clock_id: AtomicU64::new(0),
        clock_epoch: AtomicU64::new(0),
        clock_source: AtomicU8::new(CaptureClockSource::Unknown as u8),
    });
    Some((
        PostIngress {
            binding,
            tx,
            state: Arc::clone(&state),
            channels,
            frame_limit: expected_frames,
            next: 0,
            next_clock: None,
            rate,
        },
        PostCaptureReader {
            binding,
            capture_id,
            rx,
            state: Arc::clone(&state),
            expected_samples,
            channels,
            rate,
            samples,
            delivered: false,
        },
        state,
    ))
}

/// Original POST input and its exact native callback identity. Construct this
/// at the POST caller, never from the output after U02 clears it.
pub struct PostObservedBlock<'a> {
    pub binding: ProbeRunBinding,
    pub first_frame: u64,
    pub sample_rate_hz: Option<u32>,
    pub route: Option<Route>,
    pub callback_ns: Option<u64>,
    pub clock: Option<ProbeRenderClock>,
    pub frames: u32,
    pub channels: usize,
    pub input: &'a [f32],
}

impl PostIngress {
    /// Detached U02→SPSC bridge: one POST callback clears its output and
    /// offers only its original input with that consumed clear receipt.
    /// Never starts mute, admits a host, arms PRE, or allocates.
    pub fn observe_muted_callback(
        &mut self,
        mute: &mut PostMute,
        output: &mut [&mut [f32]],
        block: PostObservedBlock<'_>,
    ) -> (PostOutputReceipt, bool) {
        // Do not let stale/incomplete observation skip the active safety
        // fence. Only the exact valid block may be recorded after the clear.
        let (receipt, clear) = mute.clear_output_for_capture(
            output,
            block.frames,
            block.sample_rate_hz,
            block.route,
            block.callback_ns,
            block.clock,
        );
        if block.binding != self.binding || self.state.phase.load(Ordering::Acquire) != OPEN {
            return (receipt, false);
        }
        let accepted = match (clear, block.callback_ns) {
            (Some(clear), Some(now))
                if (1..=MAX_CALLBACK_FRAMES).contains(&(block.frames as usize))
                    && block.channels == self.channels
                    && block.input.len() == block.frames as usize * self.channels =>
            {
                self.push(
                    block.binding,
                    block.first_frame,
                    block.channels,
                    now,
                    clear,
                    block.input,
                )
            }
            _ => {
                self.cancel();
                false
            }
        };
        (receipt, accepted)
    }

    /// Single POST audio producer only, with PCM already admitted by the
    /// independent route/mute gate. The callback's clear receipt is consumed:
    /// a subsequent reservation for the same route must not replay it.
    /// `first_frame` is relative to this capture, never inferred from read progress.
    fn push(
        &mut self,
        binding: ProbeRunBinding,
        first_frame: u64,
        channels: usize,
        callback_ns: u64,
        cleared_output: PostCaptureClear,
        pcm: &[f32],
    ) -> bool {
        if !self.state.owner_live.load(Ordering::Acquire) {
            self.cancel();
            return false;
        }
        if binding != self.binding
            || self.state.phase.load(Ordering::Acquire) != OPEN
            || pcm.is_empty()
        {
            return false;
        }
        let frames = pcm.len() / self.channels;
        let Some(remaining) = self.frame_limit.checked_sub(first_frame).filter(|n| *n > 0) else {
            self.cancel();
            return false;
        };
        if channels != self.channels
            || !pcm.len().is_multiple_of(self.channels)
            || frames > MAX_CALLBACK_FRAMES
            || first_frame != self.next
            || frames == 0
            || pcm.iter().any(|sample| !sample.is_finite())
        {
            self.cancel();
            return false;
        }
        let Some(clock) = cleared_output.confirmed_clock(
            self.binding.trial.route,
            self.rate,
            callback_ns,
            frames as u32,
            channels,
        ) else {
            self.cancel();
            return false;
        };
        if self.next_clock.is_some_and(|expected| expected != clock) {
            self.cancel();
            return false; // callback gap, seek, epoch/source change or reused start belongs to another take
        }
        let Some(next_position) = clock.position.checked_add(frames as i64) else {
            self.cancel();
            return false;
        };
        // The clear receipt covers the original, complete POST callback. Only
        // retain its prefix through the plan's exact end when that end falls
        // inside a host block. Never require the host to shorten a callback,
        // and never allow the unused suffix to become a second capture.
        let captured = remaining.min(frames as u64) as usize;
        let end = first_frame + captured as u64;
        let pcm = &pcm[..captured * self.channels];
        // Spend this exact callback once for the whole trial, before the ring write.
        // An old producer can still be returning from a callback when its reader
        // expires and the next repeat starts. Copying its last timestamp into the
        // new repeat would miss this in-flight claim and allow a replay.
        if callback_ns
            <= self
                .state
                .callback_watermark_ns
                .fetch_max(callback_ns, Ordering::AcqRel)
            || self.state.phase.load(Ordering::Acquire) != OPEN
            || self.tx.push_entire_slice(pcm).is_err()
        {
            self.cancel();
            return false;
        }
        if first_frame == 0 {
            self.state
                .clock_start
                .store(clock.position, Ordering::Relaxed);
            self.state.clock_id.store(clock.clock_id, Ordering::Relaxed);
            self.state.clock_epoch.store(clock.epoch, Ordering::Relaxed);
            self.state
                .clock_source
                .store(clock.source as u8, Ordering::Relaxed);
        }
        self.next = end;
        self.next_clock = Some(ProbeRenderClock {
            position: next_position,
            ..clock
        });
        if self.next == self.frame_limit {
            // Use the captured prefix if the final callback extended beyond
            // the plan. Its whole endpoint was checked above.
            self.state
                .clock_end
                .store(clock.position + captured as i64, Ordering::Relaxed);
            return self
                .state
                .phase
                .compare_exchange(OPEN, SEALED, Ordering::Release, Ordering::Relaxed)
                .is_ok();
        }
        self.state.phase.load(Ordering::Relaxed) == OPEN
    }

    /// An explicit interruption poisons any unfinished delivery, including a
    /// producer-sealed packet the worker has not yet claimed.
    pub fn cancel(&mut self) {
        self.state.invalidate_unreceived();
    }
}

impl Drop for PostIngress {
    fn drop(&mut self) {
        // Only a sealed capture survives losing its producer. Shutdown can
        // otherwise remove a callback without another chance to cancel it.
        let _ =
            self.state
                .phase
                .compare_exchange(OPEN, INVALID, Ordering::Release, Ordering::Relaxed);
    }
}

impl PostCaptureReader {
    pub(super) fn lease_live(&self, lease: &Arc<PostRepeatLease>) -> Option<bool> {
        Arc::ptr_eq(&self.state, lease).then(|| Instant::now() < self.state.deadline)
    }

    /// Called only by the one non-RT run worker. Observe the seal before the
    /// final drain so a just-published final block cannot look truncated.
    pub fn poll(&mut self) -> PostCapturePoll {
        if self.delivered {
            return PostCapturePoll::Delivered;
        }
        if !self.state.owner_live.load(Ordering::Acquire) {
            self.state.invalidate_unreceived();
            self.samples.clear();
            return PostCapturePoll::Invalid;
        }
        self.state.expire();
        let state = self.state.phase.load(Ordering::Acquire);
        if state == INVALID {
            self.samples.clear();
            return PostCapturePoll::Invalid;
        }
        // Bound one poll even if the producer continues while we consume.
        for _ in 0..self.rx.slots() {
            let Ok(sample) = self.rx.pop() else {
                break;
            };
            self.samples.push(sample);
        }
        if state != SEALED {
            return PostCapturePoll::Pending;
        }
        self.state.expire();
        // SEALED was read with Acquire above; these fields and the last PCM
        // were published together. Do not manufacture a clock from the buffer length.
        let host_span = PostCaptureHostSpan {
            source: CaptureClockSource::from_abi(self.state.clock_source.load(Ordering::Relaxed)),
            clock_id: self.state.clock_id.load(Ordering::Relaxed),
            epoch: self.state.clock_epoch.load(Ordering::Relaxed),
            start: self.state.clock_start.load(Ordering::Relaxed),
            end: self.state.clock_end.load(Ordering::Relaxed),
        };
        if host_span.source != CaptureClockSource::AudioRenderTimeline
            || host_span.clock_id == 0
            || host_span.epoch == 0
            || host_span.end.checked_sub(host_span.start)
                != Some((self.expected_samples / self.channels) as i64)
            || self.samples.len() != self.expected_samples
            || !self.state.owner_live.load(Ordering::Acquire)
            || self
                .state
                .phase
                .compare_exchange(SEALED, RECEIVED, Ordering::AcqRel, Ordering::Acquire)
                .is_err()
        {
            self.state.invalidate_unreceived();
            self.samples.clear();
            return PostCapturePoll::Invalid;
        }
        self.delivered = true;
        // The seal can have won before the lease ended, but the receiver
        // itself cannot hand evidence to a worker after the deadline.
        if !self.state.owner_live.load(Ordering::Acquire) || Instant::now() >= self.state.deadline {
            self.samples.clear();
            return PostCapturePoll::Invalid;
        }
        PostCapturePoll::Ready(FinishedPostCapture {
            binding: self.binding,
            owner_live: Arc::clone(&self.state.owner_live),
            capture_id: self.capture_id,
            channels: self.channels,
            rate: self.rate,
            host_span,
            samples: std::mem::take(&mut self.samples),
        })
    }
}

impl Drop for PostCaptureReader {
    fn drop(&mut self) {
        // A stopped worker cannot count a sealed-but-undelivered capture.
        self.state.invalidate_unreceived();
    }
}

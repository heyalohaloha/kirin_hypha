//! Fixed-capacity internal PCM/host-event handoff. A descriptor is the commit
//! record for its sample span. Stop observations may commit with no samples.
use crate::{
    playback_host_observation::NativeHostObservation,
    playback_run_host::{HostBlock, HostPlaybackMeter},
    playback_run_meter::{FinalizedRun, InputError},
};
use rtrb::{Consumer, Producer, RingBuffer};

#[derive(Clone, Copy)]
struct Receipt {
    first_input_frame: u64,
    block: HostBlock,
    samples: usize,
    lost_before: bool,
}

/// Outcome of the authoritative callback, not an estimate inferred from
/// meter activity or a playback position. The producer receives exactly one
/// outcome per callback.
pub enum CallbackAdmission<'a> {
    Pcm(&'a [f32]),
    NoPcm,
    Rejected,
}

pub struct PlaybackIngressTx {
    receipts: Producer<Receipt>,
    pcm: Producer<f32>,
    channels: usize,
    max_samples: usize,
    cursor: u64,
    lost: bool,
}

pub struct PlaybackIngressRx {
    receipts: Consumer<Receipt>,
    pcm: Consumer<f32>,
    scratch: Vec<f64>,
}

/// Construct outside the audio callback. Receipt and PCM capacities are
/// independent so a sequence of empty callbacks cannot reserve PCM space.
pub fn playback_ingress(
    receipt_capacity: usize,
    sample_capacity: usize,
    channels: usize,
    max_frames: usize,
) -> Option<(PlaybackIngressTx, PlaybackIngressRx)> {
    let max_samples = channels.checked_mul(max_frames)?;
    if receipt_capacity == 0 || max_samples == 0 || sample_capacity < max_samples {
        return None;
    }
    let (tx, rx) = RingBuffer::new(receipt_capacity);
    let (pcm_tx, pcm_rx) = RingBuffer::new(sample_capacity);
    Some((
        PlaybackIngressTx {
            receipts: tx,
            pcm: pcm_tx,
            channels,
            max_samples,
            cursor: 0,
            lost: false,
        },
        PlaybackIngressRx {
            receipts: rx,
            pcm: pcm_rx,
            scratch: vec![0.0; max_samples],
        },
    ))
}

impl PlaybackIngressTx {
    /// Invalidate continuity at an upstream drop or stream replacement, even
    /// if the missing callback had no samples. The next receipt owns the loss.
    pub fn note_discontinuity(&mut self) {
        self.lost = true;
    }

    /// Map the native callback's single admission code to the bounded handoff.
    /// The input slice is borrowed only for this call. An inconsistent receipt
    /// cannot manufacture valid samples or preserve a run across a gap.
    pub fn observe_native_callback(
        &mut self,
        native: NativeHostObservation,
        admission: u8,
        samples: &[f32],
    ) -> bool {
        let Some(block) = native.into_host_block() else {
            self.note_discontinuity();
            return false;
        };
        let admission = match admission {
            0 if samples.is_empty() => CallbackAdmission::NoPcm,
            2 if block.playing == Some(true) && !block.offline && block.frames != 0 => {
                CallbackAdmission::Pcm(samples)
            }
            _ => CallbackAdmission::Rejected,
        };
        self.observe_callback(block, admission)
    }

    /// Keep stopped/unknown transport observations even without PCM. While a
    /// host says it is playing, a missing render is a discontinuity, not a
    /// zero-amplitude render and not evidence of a complete run.
    pub fn observe_callback(
        &mut self,
        mut block: HostBlock,
        admission: CallbackAdmission<'_>,
    ) -> bool {
        match admission {
            CallbackAdmission::Pcm(pcm) => self.push(pcm, block),
            CallbackAdmission::Rejected => {
                self.skip_callback_frames(block.frames);
                false
            }
            CallbackAdmission::NoPcm => {
                if block.frames != 0 && !block.offline && block.playing == Some(true) {
                    self.skip_callback_frames(block.frames);
                }
                block.frames = 0;
                self.push(&[], block)
            }
        }
    }

    fn skip_callback_frames(&mut self, frames: usize) {
        self.note_discontinuity();
        if let Some(end) = u64::try_from(frames)
            .ok()
            .and_then(|frames| self.cursor.checked_add(frames))
        {
            self.cursor = end;
        }
    }

    pub fn push(&mut self, pcm: &[f32], block: HostBlock) -> bool {
        let first = self.cursor;
        let Some(end) = u64::try_from(block.frames)
            .ok()
            .and_then(|frames| first.checked_add(frames))
        else {
            self.note_discontinuity();
            return false;
        };
        self.cursor = end;
        if block.frames.checked_mul(self.channels) != Some(pcm.len())
            || pcm.len() > self.max_samples
            || self.receipts.slots() == 0
            || self.pcm.slots() < pcm.len()
        {
            self.note_discontinuity();
            return false;
        }
        // Single producers: after both prechecks the consumer can only make
        // more slots available. Publish the PCM first, then its receipt.
        for &sample in pcm {
            let pushed = self.pcm.push(sample);
            debug_assert!(pushed.is_ok());
        }
        let receipt = Receipt {
            first_input_frame: first,
            block,
            samples: pcm.len(),
            lost_before: self.lost,
        };
        let committed = self.receipts.push(receipt);
        debug_assert!(committed.is_ok());
        self.lost = false;
        true
    }
}

impl PlaybackIngressRx {
    pub fn consume_next(
        &mut self,
        meter: &mut HostPlaybackMeter,
        mut emit: impl FnMut(FinalizedRun),
    ) -> Result<bool, InputError> {
        let Ok(receipt) = self.receipts.pop() else {
            return Ok(false);
        };
        for dst in &mut self.scratch[..receipt.samples] {
            *dst = f64::from(self.pcm.pop().map_err(|_| InputError::Misaligned)?);
        }
        if receipt.lost_before {
            meter.invalidate_at(receipt.first_input_frame, &mut emit)?;
        }
        meter.consume(
            receipt.first_input_frame,
            &self.scratch[..receipt.samples],
            receipt.block,
            emit,
        )?;
        Ok(true)
    }
}

/// Owns one prepared stream. The producer is borrowed serially by the audio
/// callback; prepare, release and Drop must run off the audio thread after
/// host callback activity is quiescent. No callback wakes or joins the worker.
pub struct PreparedPlaybackIngress {
    tx: PlaybackIngressTx,
    close: std::sync::Arc<std::sync::atomic::AtomicBool>,
    worker: Option<std::thread::JoinHandle<Result<(), InputError>>>,
}

impl PreparedPlaybackIngress {
    pub fn prepare(
        receipt_capacity: usize,
        sample_capacity: usize,
        source: u64,
        epoch: u64,
        layout: crate::channel_layout::ChannelLayout,
        max_frames: usize,
        mut emit: impl FnMut(FinalizedRun) + Send + 'static,
    ) -> Option<Self> {
        use std::sync::{
            atomic::{AtomicBool, Ordering},
            Arc,
        };
        use std::{thread, time::Duration};
        let (tx, mut rx) = playback_ingress(
            receipt_capacity,
            sample_capacity,
            layout.channel_count(),
            max_frames,
        )?;
        let mut meter = HostPlaybackMeter::new(source, epoch, layout);
        let close = Arc::new(AtomicBool::new(false));
        let closing = Arc::clone(&close);
        let worker = thread::Builder::new()
            .name("hypha-playback-ingress".into())
            .spawn(move || {
                while !closing.load(Ordering::Acquire) {
                    // Observe shutdown even while the producer is busy.
                    for _ in 0..64 {
                        if closing.load(Ordering::Acquire) {
                            break;
                        }
                        if !rx.consume_next(&mut meter, &mut emit)? {
                            thread::park_timeout(Duration::from_millis(4));
                            break;
                        }
                    }
                }
                // Release has exclusive ownership and no callback can add to
                // the finite queue. Drain committed receipts only.
                while rx.consume_next(&mut meter, &mut emit)? {}
                Ok(())
            })
            .ok()?;
        Some(Self {
            tx,
            close,
            worker: Some(worker),
        })
    }

    pub fn observe_native_callback(
        &mut self,
        native: NativeHostObservation,
        admission: u8,
        samples: &[f32],
    ) -> bool {
        // Completion is a nonblocking state check, never a join on the callback.
        if self
            .worker
            .as_ref()
            .is_none_or(std::thread::JoinHandle::is_finished)
        {
            return false;
        }
        self.tx.observe_native_callback(native, admission, samples)
    }

    pub fn release(mut self) -> std::thread::Result<Result<(), InputError>> {
        self.stop()
    }

    fn stop(&mut self) -> std::thread::Result<Result<(), InputError>> {
        let Some(worker) = self.worker.take() else {
            return Ok(Ok(()));
        };
        self.close.store(true, std::sync::atomic::Ordering::Release);
        worker.thread().unpark();
        worker.join()
    }
}

impl Drop for PreparedPlaybackIngress {
    fn drop(&mut self) {
        let _ = self.stop();
    }
}

#[cfg(test)]
#[path = "playback_run_ingress_tests.rs"]
mod tests;

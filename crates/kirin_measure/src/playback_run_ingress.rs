//! Fixed-capacity internal PCM/host-event handoff. A descriptor is the commit
//! record for its sample span. Stop observations may commit with no samples.
use crate::{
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

#[cfg(test)]
#[path = "playback_run_ingress_tests.rs"]
mod tests;

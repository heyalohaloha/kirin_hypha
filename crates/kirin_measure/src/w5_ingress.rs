//! Metadata travels beside the exact Watch PCM lane, never the Record spool.
use super::{
    meter_window::{W5ActiveSpan, W5MeterIdentity},
    AcceptedWatchRange, W5Binding,
};

const CAPACITY: usize = 128;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct W5MeterReceipt {
    pub binding: W5Binding,
    pub pre_owner: [u64; 2],
    pub pre_run: u64,
    pub local_run: u64,
    pub clock_revision: u64,
    pub format_generation: u64,
    pub post_ticket: u64,
    pub project_start: i64,
    pub pre_processing_start: i64,
    pub rate: u32,
    pub channels: u32,
    pub pre_pdc_generation: u64,
    pub post_pdc_generation: u64,
}

#[derive(Clone, Copy)]
pub struct W5QueuedReceipt {
    range: AcceptedWatchRange,
    proof: W5MeterReceipt,
}

impl W5QueuedReceipt {
    pub fn new(range: AcceptedWatchRange, proof: W5MeterReceipt, channels: u32) -> Option<Self> {
        let size = range.end_sample.checked_sub(range.first_sample)?;
        (range.ring_incarnation != 0
            && range.ring_incarnation != u64::MAX
            && range.capture_epoch != 0
            && range.callback_id != 0
            && range.end_sample != u64::MAX
            && size > 0
            && (1..=2).contains(&channels)
            && size.is_multiple_of(u64::from(channels))
            && range.first_sample.is_multiple_of(u64::from(channels))
            && proof.channels == channels
            && proof.rate != 0
            && proof.pre_run != 0
            && !proof.pre_owner.contains(&0)
            && proof.local_run != 0
            && proof.clock_revision != 0
            && proof.format_generation != 0
            && (proof.post_ticket == 0 || proof.binding.binding_revision != 0)
            && (proof.post_pdc_generation == 0
                || (proof.pre_pdc_generation != 0 && proof.post_ticket != 0))
            && (proof.pre_pdc_generation == 0
                || proof.post_ticket == 0
                || proof.post_pdc_generation != 0))
            .then_some(Self { range, proof })
    }

    fn active_slice(self, start: u64) -> Option<W5ActiveSpan> {
        let p = self.proof;
        let channels = u64::from(p.channels);
        let offset = start.checked_sub(self.range.first_sample)?;
        if !offset.is_multiple_of(channels) {
            return None;
        }
        let offset = i64::try_from(offset / channels).ok()?;
        Some(W5ActiveSpan {
            identity: W5MeterIdentity {
                pre_owner: p.pre_owner,
                pre_run: p.pre_run,
                pre_pdc_generation: p.pre_pdc_generation,
                post_pdc_generation: p.post_pdc_generation,
                selected_post: (p.post_ticket != 0).then_some((p.binding, p.post_ticket)),
                local_ring: self.range.ring_incarnation,
                local_capture_epoch: self.range.capture_epoch,
                local_run: p.local_run,
                local_clock_revision: p.clock_revision,
                local_format_generation: p.format_generation,
                rate: p.rate,
                channels: p.channels,
            },
            project_start: p.project_start.checked_add(offset)?,
            pre_processing_start: p.pre_processing_start.checked_add(offset)?,
        })
    }
}

struct EvidenceInbox {
    lane: rtrb::Consumer<W5QueuedReceipt>,
    peek: Option<W5QueuedReceipt>,
}

/// The PCM consumer and optional receipt consumer are paired at initialisation and watchdog swap.
pub struct W5WatchConsumer {
    pcm: rtrb::Consumer<f32>,
    // Allocated only by the non-RT owner; do not enlarge the existing Record lane enum.
    inbox: Option<Box<EvidenceInbox>>,
}

impl From<rtrb::Consumer<f32>> for W5WatchConsumer {
    fn from(pcm: rtrb::Consumer<f32>) -> Self {
        Self { pcm, inbox: None }
    }
}

pub fn pair(pcm: rtrb::Consumer<f32>) -> (rtrb::Producer<W5QueuedReceipt>, W5WatchConsumer) {
    let (producer, proof_lane) = rtrb::RingBuffer::new(CAPACITY);
    (
        producer,
        W5WatchConsumer {
            pcm,
            inbox: Some(Box::new(EvidenceInbox {
                lane: proof_lane,
                peek: None,
            })),
        },
    )
}

impl W5WatchConsumer {
    pub(crate) fn slots(&self) -> usize {
        self.pcm.slots()
    }

    pub(crate) fn pop(&mut self) -> Result<f32, ()> {
        self.pcm.pop().map_err(|_| ())
    }

    /// Only the corresponding *popped* sample coordinates may be inspected.
    pub(crate) fn visit_popped(
        &mut self,
        mut start: u64,
        end: u64,
        mut visit: impl FnMut(u64, u64, Option<W5ActiveSpan>),
    ) {
        let Some(inbox) = self.inbox.as_mut() else {
            if start < end {
                visit(start, end, None);
            }
            return;
        };
        while start < end {
            let Some(next) = inbox.peek.take().or_else(|| inbox.lane.pop().ok()) else {
                visit(start, end, None);
                return;
            };
            let range = next.range;
            if range.end_sample <= start {
                continue;
            }
            if range.first_sample > start {
                let until = end.min(range.first_sample);
                visit(start, until, None);
                inbox.peek = Some(next);
                start = until;
            } else {
                let until = end.min(range.end_sample);
                visit(start, until, next.active_slice(start));
                if until < range.end_sample {
                    inbox.peek = Some(next);
                }
                start = until;
            }
        }
    }
}

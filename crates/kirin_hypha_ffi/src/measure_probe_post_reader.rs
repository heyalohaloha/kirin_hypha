// Non-realtime receipt and drop behavior for a staged POST capture.
use super::*;

impl PostRepeatLease {
    pub(super) fn deadline_passed(&self) -> bool {
        #[cfg(test)]
        if self.expired_for_test.load(Ordering::Acquire) {
            return true;
        }
        Instant::now() >= self.deadline
    }
}

impl PostCaptureReader {
    pub(crate) fn deadline_passed(&self) -> bool {
        self.state.deadline_passed()
    }

    /// Tests cannot wait 180 seconds for an offer to run out.
    #[cfg(test)]
    pub(crate) fn expire_for_test(&self) {
        self.state.expired_for_test.store(true, Ordering::Release);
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
            source: CaptureClockSource::from_probe_abi(
                self.state.clock_source.load(Ordering::Relaxed),
            ),
            clock_id: self.state.clock_id.load(Ordering::Relaxed),
            epoch: self.state.clock_epoch.load(Ordering::Relaxed),
            start: self.state.clock_start.load(Ordering::Relaxed),
            end: self.state.clock_end.load(Ordering::Relaxed),
        };
        if !(host_span.source == CaptureClockSource::AudioRenderTimeline
            || (host_span.source == CaptureClockSource::StoppedPair && host_span.start >= 0))
            || host_span.clock_id == 0
            || host_span.epoch == 0
            || host_span.end.checked_sub(host_span.start)
                != Some((self.samples.len() / self.channels) as i64)
            || self.samples.is_empty()
            || self.samples.len() > self.expected_samples
            || (self.samples.len() != self.expected_samples
                && !self.state.sealed_early.load(Ordering::Relaxed))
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
        // Even a successful seal cannot authorize a late receipt.
        if !self.state.owner_live.load(Ordering::Acquire) || Instant::now() >= self.state.deadline {
            self.state.phase.store(INVALID, Ordering::Release);
            self.samples.clear();
            return PostCapturePoll::Invalid;
        }
        self.delivered = true;
        PostCapturePoll::Ready(FinishedPostCapture {
            binding: self.binding,
            owner_live: Arc::clone(&self.state.owner_live),
            deadline: self.state.deadline,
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

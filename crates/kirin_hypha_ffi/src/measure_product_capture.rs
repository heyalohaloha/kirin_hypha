#[repr(C)]
#[derive(Clone, Copy, PartialEq, Eq)]
struct Host {
    os: [u8; 128],
    arch: [u8; 32],
    executable: [u8; 128],
    version: [u8; 128],
    prepare: u64,
    clock_epoch: u64,
    device_identity: u64,
    rate: u32,
    buffer: u32,
    frames: u32,
    wrapper: u8,
    channels: u8,
    precision: u8,
    clock_source: u8,
}
#[repr(C)]
#[derive(Clone, Copy, PartialEq, Eq)]
struct Endpoint {
    host: Host,
    build: [u8; 128],
    project: [u8; 65],
    instance: [u8; 65],
    process: u32,
    post: u8,
    route: u8,
    topology: u64,
}
#[repr(C)]
#[derive(Clone, Copy, PartialEq, Eq)]
struct Pair {
    pre: Endpoint,
    post: Endpoint,
    generation: u64,
    clock: u64,
    plan: u64,
    run: u64,
    take: u64,
}
#[repr(C)]
#[derive(Clone, Copy, PartialEq, Eq)]
pub struct Prepared {
    pair: Pair,
    preparation: u64,
}

fn read(raw: &[u8]) -> Option<&str> {
    let len = raw.iter().position(|&b| b == 0)?;
    if len == 0 || raw[len..].iter().any(|&b| b != 0) {
        return None;
    }
    std::str::from_utf8(&raw[..len]).ok()
}

impl Host {
    fn observed(&self) -> Option<(ExactHost<'_>, ProbeCallbackFormat)> {
        let host = ExactHost {
            os_build: read(&self.os)?,
            process_architecture: read(&self.arch)?,
            executable: read(&self.executable)?,
            version: read(&self.version)?,
        };
        let format = QualifiedProbeFormat {
            wrapper: match (self.wrapper, self.clock_source) {
                (1, 2) => Wrapper::Au,
                (2, 1) => Wrapper::Vst3,
                (2, code) if code == kirin_measure::CaptureClockSource::StoppedPair as u8 => Wrapper::Vst3,
                (3, 3) => Wrapper::Aax,
                _ => return None,
            },
            rate_hz: self.rate,
            buffer_frames: self.buffer,
            callback_frames: self.frames,
            channels: self.channels,
            precision: match self.precision {
                32 => ProbePrecision::Float,
                64 => ProbePrecision::Double,
                _ => return None,
            },
        };
        NonZeroU64::new(self.clock_epoch)?;
        Some((
            host,
            ProbeCallbackFormat {
                format,
                prepare_epoch: NonZeroU64::new(self.prepare)?,
            },
        ))
    }
}

pub(super) struct ProductCapture {
    reader: PostCaptureReader,
    capture: Option<FinishedPostCapture>,
    _owner: Arc<MeasureResultOwner>,
    phase: Phase,
    table: Arc<ProbeTable>,
    binding: ProbeRunBinding,
    delivered: bool,
    spec: Prepared,
    limit: i16,
    automatic: u8,
    // Keep the measured primary-channel lag separate from the conservative stereo release limit.
    observed_delay: Option<f64>,
}

impl ProductCapture {
    pub(super) fn resolve(&mut self, pre: &mut super::PreparedSignalPre, post: &super::SignalPostStopControl) {
        if self.delivered || self.capture.is_none() {
            return;
        }
        self.delivered = true;
        let lag = catch_unwind(AssertUnwindSafe(|| self.delay(pre))).ok().flatten();
        // A moved path can never prove reachability for the next stage.
        // Its actual longer lag must still protect the current POST tail.
        self.observed_delay = lag.filter(|_| !self.phase.origin.changed).map(|(measured, _)| measured);
        post.finish_product_delay(lag.map(|(_, ceiling)| ceiling));
    }

    fn delay(&mut self, pre: &mut super::PreparedSignalPre) -> Option<(f64, u32)> {
        let capture = self.capture.as_ref()?;
        let span = capture.host_span()?;
        let required = if self.spec.pair.pre.host.clock_source == kirin_measure::CaptureClockSource::StoppedPair as u8 {
            kirin_measure::CaptureClockSource::StoppedPair
        } else {
            kirin_measure::CaptureClockSource::AudioRenderTimeline
        };
        if span.source != required || span.clock_id != self.spec.pair.clock || span.epoch != self.spec.preparation {
            return None;
        }
        let pcm = capture.samples()?;
        let written = pre.take_written_span()?;
        let full = self.table.samples();
        let offset = ProbeSpanExpectation {
            binding: self.binding,
            prior: None,
            frame_count: full.len(),
            program_digest: self.table.program_digest(),
        }
        .pre_offset(
            &written,
            ProbeRenderClock {
                source: span.source,
                clock_id: span.clock_id,
                epoch: span.epoch,
                position: span.start,
            },
        )?;
        let rate = capture.sample_rate_hz();
        let count = capture.channels();
        let mark = full.get(..self.table.sync_frames())?;
        let length = mark.len().min(4096);
        let start = (mark.len() - length) / 2;
        let reference = &mark[start..start + length];
        let available = pcm.len().checked_div(count)?.checked_sub(offset + full.len())?;
        let max_lag = available.min(rate as usize * 2);
        if max_lag == 0 {
            return None;
        }
        let mut largest = 0_u32;
        let mut primary = None;
        if !(1..=2).contains(&count) || usize::from(self.spec.pair.post.host.channels) != count {
            return None;
        }
        let mut peaks = [None; 2];
        for (channel, selected) in peaks.iter_mut().enumerate().take(count) {
            let input: Vec<_> = pcm
                .chunks_exact(count)
                .skip(offset + start)
                .take(max_lag + length)
                .map(|frame| frame[channel])
                .collect();
            let (proof, bin) = estimate_pilot_delay_with_bin(reference, &input, rate, max_lag).ok()?;
            let lag = proof.lag_samples;
            *selected = Some(bin);
            // A peak on the upper edge is not bounded by this observation.
            if !lag.is_finite() || lag < 0. || lag.ceil() >= max_lag as f64 {
                return None;
            }
            if channel == 0 {
                primary = Some(lag);
            }
            largest = largest.max(lag.ceil() as u32);
        }
        let trial = self.binding.trial();
        let first = matches!(self.phase.schedule, Schedule::Safety(_))
            && trial.ordinal == 1 && trial.peak_cdbfs == -6000;
        self.phase.origin.check(first, peaks);
        self.phase.span = Some(written);
        Some((primary?, largest))
    }

    pub(super) fn poll(&mut self) -> bool {
        match self.reader.poll() {
            PostCapturePoll::Pending | PostCapturePoll::Delivered => true,
            PostCapturePoll::Invalid => false,
            PostCapturePoll::Ready(data) => {
                self.capture = Some(data);
                true
            }
        }
    }
}

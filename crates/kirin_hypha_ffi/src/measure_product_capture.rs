use kirin_measure::measure_probe_gate::SILENCE_PEAK;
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
#[test]
fn host_evidence_abi_layout() {
    assert_eq!(std::mem::size_of::<Host>(), 456);
    assert_eq!(std::mem::align_of::<Host>(), 8);
    assert_eq!(std::mem::offset_of!(Host, os), 0);
    assert_eq!(std::mem::offset_of!(Host, arch), 128);
    assert_eq!(std::mem::offset_of!(Host, executable), 160);
    assert_eq!(std::mem::offset_of!(Host, version), 288);
    assert_eq!(std::mem::offset_of!(Host, prepare), 416);
    assert_eq!(std::mem::offset_of!(Host, clock_epoch), 424);
    assert_eq!(std::mem::offset_of!(Host, device_identity), 432);
    assert_eq!(std::mem::offset_of!(Host, rate), 440);
    assert_eq!(std::mem::offset_of!(Host, buffer), 444);
    assert_eq!(std::mem::offset_of!(Host, frames), 448);
    assert_eq!(std::mem::offset_of!(Host, wrapper), 452);
    assert_eq!(std::mem::offset_of!(Host, channels), 453);
    assert_eq!(std::mem::offset_of!(Host, precision), 454);
    assert_eq!(std::mem::offset_of!(Host, clock_source), 455);
    assert_eq!(std::mem::offset_of!(Endpoint, wired), 722);
    assert_eq!(std::mem::offset_of!(Endpoint, topology), 728);
    assert_eq!(std::mem::size_of::<Endpoint>(), 736);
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
    /// POST only: 1 when the DAW answered that nothing but its own track carries the
    /// chosen PRE's sound out. Anything unread is 0, which keeps the second press.
    wired: u8,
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
    fn exact_identity(&self) -> Option<ExactHost<'_>> {
        Some(ExactHost {
            os_build: read(&self.os)?,
            process_architecture: read(&self.arch)?,
            executable: read(&self.executable)?,
            version: read(&self.version)?,
        })
    }

    fn observed(&self) -> Option<(ExactHost<'_>, ProbeCallbackFormat)> {
        let host = self.exact_identity()?;
        let format = QualifiedProbeFormat {
            wrapper: match (self.wrapper, self.clock_source) {
                (1, 2) => Wrapper::Au,
                (2, 1) => Wrapper::Vst3,
                (1 | 2, code) if code == kirin_measure::CaptureClockSource::StoppedPair as u8 => {
                    if self.wrapper == 1 {
                        Wrapper::Au
                    } else {
                        Wrapper::Vst3
                    }
                }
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

/// # Safety
/// POST message thread only, never RT. `host` is one valid HostEvidence of
/// `bytes` bytes. It only gates the offer to confirm a device buffer (a row of
/// the shipped table for this host and wrapper); it never admits a pair.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_family_open_v1(host: *const u8, bytes: u32) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let host = host.cast::<Host>();
        if host.is_null() || bytes as usize != size_of::<Host>() || !host.is_aligned() {
            return 0;
        }
        let host = unsafe { &*host };
        host.observed().is_some_and(|(exact, callback)| {
            kirin_measure::measure_probe_gate::qualification::family_row_open(
                exact,
                callback.format.wrapper,
            )
        }) as u8
    }))
    .unwrap_or(0)
}

/// # Safety
/// POST message thread only. host must point to a valid Host ABI record of
/// bytes bytes; only exact identity and wrapper are read. 0 unknown, 1 listed,
/// 2 not listed. Never a route offer or qualification result.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_family_copy_state_v1(
    host: *const u8,
    bytes: u32,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let host = host.cast::<Host>();
        if host.is_null() || bytes as usize != size_of::<Host>() || !host.is_aligned() {
            return 0;
        }
        let host = unsafe { &*host };
        let wrapper = match host.wrapper {
            1 => Wrapper::Au,
            2 => Wrapper::Vst3,
            3 => Wrapper::Aax,
            _ => return 0,
        };
        let Some(identity) = host.exact_identity() else {
            return 0;
        };
        if kirin_measure::measure_probe_gate::qualification::family_row_open(identity, wrapper) {
            1
        } else {
            2
        }
    }))
    .unwrap_or(0)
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
    // This take's returned onset and tail, with its measured release ceiling.
    drained: Option<(DrainObservation, u32)>,
    // Channels whose test sound the delay search did not find: 1 left, 2 right.
    missing: u8,
}

impl ProductCapture {
    /// Set once the whole capture has been read and a channel never came back.
    pub(super) fn missing_return(&self) -> u8 {
        self.missing
    }

    pub(super) fn resolve(
        &mut self,
        pre: &mut super::PreparedSignalPre,
        post: &super::SignalPostStopControl,
    ) {
        if self.delivered || self.capture.is_none() {
            return;
        }
        self.delivered = true;
        self.phase.noise = post.noise();
        let lag = catch_unwind(AssertUnwindSafe(|| self.delay(pre)))
            .ok()
            .flatten();
        // A moved path can never prove reachability for the next stage.
        // Its actual longer lag must still protect the current POST tail.
        self.observed_delay = lag.and_then(|(measured, _, admitted)| admitted.then_some(measured));
        let frames = i64::try_from(self.table.samples().len()).ok();
        self.drained = lag
            .filter(|l| l.2)
            .and_then(|(_, ceiling, _)| Some((post.drain_observation(frames?)?, ceiling)));
        post.finish_product_delay(lag.map(|(_, ceiling, _)| ceiling));
    }

    fn delay(&mut self, pre: &mut super::PreparedSignalPre) -> Option<(f64, u32, bool)> {
        let capture = self.capture.as_ref()?;
        let span = capture.host_span()?;
        let required = if self.spec.pair.pre.host.clock_source
            == kirin_measure::CaptureClockSource::StoppedPair as u8
        {
            kirin_measure::CaptureClockSource::StoppedPair
        } else {
            kirin_measure::CaptureClockSource::AudioRenderTimeline
        };
        if span.source != required
            || span.clock_id != self.spec.pair.clock
            || span.epoch != self.spec.preparation
        {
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
        let with_leading = pilot_content::uses_leading_marker(
            self.spec.pair.post.host.wrapper,
            cfg!(target_os = "macos"),
        );
        // Leave the complementary leading quarter out of the main match.
        let length = if with_leading {
            mark.len() / 2
        } else {
            mark.len()
        }
        .min(4096);
        let start = (mark.len() - length) / 2;
        let reference = &mark[start..start + length];
        let available = pcm
            .len()
            .checked_div(count)?
            .checked_sub(offset + full.len())?;
        let max_lag = available.min(rate as usize * 2);
        if max_lag == 0 {
            return None;
        }
        let mut largest = 0_u32;
        let mut primary = None;
        if !(1..=2).contains(&count) || usize::from(self.spec.pair.post.host.channels) != count {
            return None;
        }
        let trial = self.binding.trial();
        let first = matches!(self.phase.schedule, Schedule::Safety(_))
            && trial.ordinal == 1
            && trial.peak_cdbfs == -6000;
        let mut content = true;
        let mut safe_sync = true;
        let mut peaks = [None; 2];
        for (channel, selected) in peaks.iter_mut().enumerate().take(count) {
            let input: Vec<_> = pcm
                .chunks_exact(count)
                .skip(offset + start)
                .take(max_lag + length)
                .map(|frame| frame[channel])
                .collect();
            let read = estimate_pilot_delay_with_bin(reference, &input, rate, max_lag).or_else(|e| {
                if e == DelayError::OutOfRange {
                    return Err(e);
                }
                let whole: Vec<_> = pcm
                    .chunks_exact(count)
                    .skip(offset)
                    .take(max_lag + mark.len())
                    .map(|frame| frame[channel])
                    .collect();
                estimate_whole_mark_delay_with_bin(mark, &whole, rate, max_lag).map_err(|_| e)
            });
            let Ok((proof, bin)) = read else {
                // Only a lane in which nothing at all came back is a missing one. A test
                // sound buried in the chain's own sound is not: that take goes on as before.
                if input
                    .iter()
                    .any(|s| s.is_nan() || s.abs() >= SILENCE_PEAK)
                {
                    self.missing = 0;
                    return None;
                }
                // One lane is both; a silent lane does not hide the other one.
                self.missing |= if count == 1 { 3 } else { 1 << channel };
                continue;
            };
            let lag = proof.lag_samples;
            *selected = Some(bin);
            // Compare only the common sync marker, aligned independently
            // on each lane. The following body may intentionally be one-sided.
            if count == 2 {
                let emitted = if channel == 0 {
                    mark
                } else {
                    self.table
                        .right_samples()
                        .unwrap_or(full)
                        .get(..mark.len())?
                };
                let peak = |pcm: &[f32]| pcm.iter().fold(0_f32, |p, x| p.max(x.abs()));
                // The delay search may omit a leading marker. The safety
                // comparison covers the entire sync, ending before the body.
                let sent = peak(emitted);
                let begin = (offset + bin).checked_mul(count)?;
                let returned = pcm.get(begin..begin + mark.len() * count)?;
                // An equaliser moves the winning bin behind the first arrival, so the
                // end of this window can already hold the louder body of either lane.
                let close = mark.len() / 4;
                let body = |pcm: &[f32]| peak(&pcm[mark.len()..pcm.len().min(mark.len() + close)]);
                let next = self.table.right_samples().map_or(0., body).max(body(full));
                let (inside, end) = returned.split_at((mark.len() - close) * count);
                let received = |pcm: &[f32]| {
                    pcm.chunks_exact(count)
                        .fold(0_f32, |p, frame| p.max(frame[channel].abs()))
                };
                safe_sync &= sent > 0.
                    && received(inside) < 10. * sent
                    && received(end) < 10. * sent.max(next);
            }
            // A peak on the upper edge is not bounded by this observation.
            if !lag.is_finite() || lag < 0. || lag.ceil() >= max_lag as f64 {
                return None;
            }
            if channel == 0 {
                primary = Some(lag);
            }
            largest = largest.max(lag.ceil() as u32);
            if first && with_leading {
                content &= pilot_content::confirms_leading_marker(
                    mark, pcm, count, channel, offset, bin, rate,
                );
            }
        }
        if self.missing != 0 {
            return None;
        }
        // Missing first content proof denies later stages. Preserve the conservative
        // measured tail for the existing release path, even when admission failed.
        let admitted = if first && !content {
            self.phase.origin.reject_unverified_first();
            false
        } else {
            self.phase.origin.check(first, peaks, rate)
        };
        let admitted = admitted && safe_sync;
        if admitted {
            self.phase.span = Some(written);
        }
        // Keep the measured tail even when amplification vetoes the next stage.
        Some((primary?, largest, admitted))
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

//! Qualification-only control ABI. All calls here are off the audio thread.
use super::*;
use crate::measure_display_ffi::post_capture::{
    self, FinishedPostCapture, PostCapturePoll, PostCaptureReader, PostCaptureSpec,
};
use kirin_measure::{
    measure_export::{self, Plan, SignalKind, Source, SyncPrefix},
    measure_probe_delay::estimate_pilot_delay_with_bin,
    measure_probe_gate::{
        qualification::*, ProbeRenderClock, ProbeRepeatMark, ProbeRepeatSeries,
        ProbeSpanExpectation, Route, Wrapper,
    },
    measure_probe_signal::{Probe, ProbePlan, RESPONSE_FRAMES, SYNC_FRAMES},
    measure_probe_stages::{StageState, VerdictEvidence},
    measure_result_owner::{MeasureResultOwner, MeasureRunContext, MeasureTicket},
};
use serde_json::Value;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::{
    ptr, slice,
    sync::atomic::{AtomicBool, AtomicU64},
    time::Duration,
};

pub struct Session {
    admission: Arc<ApprovedProbeRoute>,
    ticket: MeasureTicket,
    _owner: MeasureResultOwner,
    pre: ProbeCallbackFormat,
    post: ProbeCallbackFormat,
    next: Option<ProbeStages>,
    repeats: Option<ProbeRepeatSeries>,
    measured: u8,
    take: Option<Take>,
    tone: bool,
    sequence: u64,
    watermark: Arc<AtomicU64>,
    prior: Option<(ProbeRenderClock, i64)>,
    route: Route,
    source: kirin_measure::CaptureClockSource,
    prior_bins: Option<[usize; 2]>,
    prior_closed: i64,
    accepted: u8,
}

struct Take {
    reader: PostCaptureReader,
    capture: Option<FinishedPostCapture>,
    binding: ProbeRunBinding,
    mark: Option<ProbeRepeatMark>,
    table: Arc<ProbeTable>,
}

fn identity(v: &Value) -> Option<ExactHost<'_>> {
    Some(ExactHost {
        os_build: v["os_build"].as_str()?,
        process_architecture: v["architecture"].as_str()?,
        executable: v["executable"].as_str()?,
        version: v["host_version"].as_str()?,
    })
}

fn format(v: &Value) -> Option<QualifiedProbeFormat> {
    Some(QualifiedProbeFormat {
        wrapper: match v["wrapper"].as_u64()? {
            1 => Wrapper::Au,
            2 => Wrapper::Vst3,
            3 => Wrapper::Aax,
            _ => return None,
        },
        precision: match v["precision"].as_u64()? {
            32 => ProbePrecision::Float,
            64 => ProbePrecision::Double,
            _ => return None,
        },
        rate_hz: v["rate_hz"].as_u64()?.try_into().ok()?,
        buffer_frames: v["buffer_frames"].as_u64()?.try_into().ok()?,
        callback_frames: v["frames"].as_u64()?.try_into().ok()?,
        channels: v["channels"].as_u64()?.try_into().ok()?,
    })
}

fn create(v: &Value, route: Route, epochs: [u64; 2]) -> Option<Session> {
    let side = |name: &str, epoch| {
        Some(ProbeCallbackFormat {
            format: format(&v[name])?,
            prepare_epoch: NonZeroU64::new(epoch)?,
        })
    };
    let pre = side("pre", epochs[0])?;
    let post = side("post", epochs[1])?;
    let admission = qualification_pair(
        (identity(&v["pin"])?, format(&v["pin"])?),
        route,
        (identity(&v["pre"])?, pre),
        (identity(&v["post"])?, post),
    )?;
    let f = pre.format;
    use kirin_measure::CaptureClockSource;
    let source = match v.get("clock_source") {
        None => CaptureClockSource::AudioRenderTimeline, // legacy native caller
        Some(value) => CaptureClockSource::from_probe_abi(value.as_u64()?.try_into().ok()?),
    };
    match source {
        CaptureClockSource::AudioRenderTimeline => {}
        CaptureClockSource::StoppedPair
            if f.wrapper == Wrapper::Vst3 && route.plan == route.prepare_epoch => {}
        _ => return None,
    }
    let tone = v["tone"].as_bool()?;
    // A compressor experiment may explicitly select the next 6 dB step.
    // Never raise a sweep or an unspecified level implicitly.
    let limit = match v["peak_dbfs"].as_i64()? {
        -20 => -2000,
        -14 if tone => -1400,
        _ => return None,
    };
    let mut owner = MeasureResultOwner::new()?;
    let ticket = owner.begin(MeasureRunContext {
        project_hash: v["project"].as_str()?.into(),
        pre_instance_id: v["pre_id"].as_str()?.into(),
        post_instance_id: v["post_id"].as_str()?.into(),
        wrapper: match f.wrapper {
            Wrapper::Au => measure_export::Wrapper::Au,
            Wrapper::Vst3 => measure_export::Wrapper::Vst3,
            Wrapper::Aax => measure_export::Wrapper::Aax,
        },
        sample_rate_hz: f.rate_hz,
        buffer_frames: f.buffer_frames,
        source: Source::Signal,
        plan: Plan {
            id: "U07Q".into(),
            signal: Some(if tone {
                SignalKind::Sine
            } else {
                SignalKind::Sweep
            }),
            seed: None,
            levels_dbfs: vec![f64::from(limit) / 100.],
            frequencies_hz: if tone { vec![1000.] } else { vec![] },
            step_frames: vec![],
            sync_prefix: Some(SyncPrefix {
                frames: SYNC_FRAMES,
                peak_dbfs: f64::from(limit) / 100.,
            }),
            duration_samples: u64::from(RESPONSE_FRAMES),
            repeats: 3,
            delay_samples: None,
            calibration_id: None,
        },
    })?;
    Some(Session {
        admission: Arc::new(admission),
        ticket,
        _owner: owner,
        pre,
        post,
        next: Some(ProbeStages::prepare(route, limit)?),
        repeats: None,
        measured: 0,
        take: None,
        tone,
        sequence: 0,
        watermark: Arc::new(AtomicU64::new(0)),
        prior: None,
        route,
        source,
        prior_bins: None,
        prior_closed: 0,
        accepted: 0,
    })
}

impl Session {
    fn prepare(&mut self, id: NonZeroU64) -> Option<Box<KirinSignalTrialOwner>> {
        if self.accepted >= 7 || self.take.is_some() || id.get() <= self.sequence {
            return None;
        }
        self.sequence = id.get();
        let (stages, mark) = if let Some(series) = self.repeats.as_mut() {
            let (stages, mark) = series.prepare_next(id)?;
            (stages, Some(mark))
        } else {
            (self.next.take()?, None)
        };
        let StageState::AwaitingPress(trial) = stages.state() else {
            return None;
        };
        if trial.route != self.route || trial.ordinal != (self.accepted + 1).min(4) {
            return None;
        }
        let binding = ProbeRunBinding::new(self.ticket, trial);
        let rate = self.pre.format.rate_hz;
        let peak_dbfs = f64::from(trial.peak_cdbfs) / 100.;
        let table = Arc::new(
            ProbePlan {
                rate_hz: rate,
                seed: 0,
                sync_peak_dbfs: Some(peak_dbfs),
                probe: if self.tone {
                    Probe::Sine {
                        hz: 1000.,
                        frames: RESPONSE_FRAMES,
                        peak_dbfs,
                    }
                } else {
                    Probe::Sweep { peak_dbfs }
                },
            }
            .build_offline()
            .ok()?,
        );
        // Lead for mute/service and a full second after the sweep. Never
        // truncate the waveform to fit an unsupported capture rate.
        let (ingress, reader, _) = post_capture::prepare(PostCaptureSpec {
            binding,
            capture_id: id,
            channels: usize::from(self.pre.format.channels),
            expected_frames: table.samples().len() as u64 + u64::from(rate) * 2,
            rate,
            callback_watermark_ns: Arc::clone(&self.watermark),
            owner_live: Arc::new(AtomicBool::new(true)),
            deadline: Instant::now() + Duration::from_secs(180),
        })?;
        let parts = SignalTrialParts::prepare(
            Arc::clone(&self.admission),
            binding,
            id,
            self.pre,
            self.post,
            stages,
            Arc::clone(&table),
            ingress,
        )?;
        self.take = Some(Take {
            reader,
            capture: None,
            binding,
            mark,
            table,
        });
        Some(KirinSignalTrialOwner::from_prepared(parts))
    }

    fn conclude(
        &mut self,
        owner: &mut KirinSignalTrialOwner,
        a: &[f32],
        b: &[f32],
        first: i64,
        end: i64,
    ) -> Option<u8> {
        let take = self.take.take()?;
        let capture = take.capture?;
        let span = capture.host_span()?;
        let relative = self.source == kirin_measure::CaptureClockSource::StoppedPair;
        if span.source != self.source
            || span.clock_id != self.route.plan
            || span.epoch != self.route.prepare_epoch
            || (self.accepted == 0) != self.prior.is_none()
            || (self.accepted == 0) != self.prior_bins.is_none()
            || (self.accepted >= 4) != take.mark.is_some()
            || (relative && (first < self.prior_closed || span.start < self.prior_closed))
        {
            return None;
        }
        let pcm = capture.samples()?;
        let mut pre = owner.take_returned_pre()?;
        let written = pre.take_written_span()?;
        let reference = take.table.samples();
        let offset = ProbeSpanExpectation {
            binding: take.binding,
            prior: self.prior,
            frame_count: reference.len(),
            program_digest: take.table.program_digest(),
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
        let channels = capture.channels();
        if !(1..=2).contains(&channels) {
            return None;
        }
        let mut bins = [0usize; 2];
        if end <= first
            || first > span.start
            || end < span.end
            || first < 0
            || usize::try_from(end - first).ok()?.checked_mul(channels)? != a.len()
            || a.len() != b.len()
            || b.iter().any(|s| !s.is_finite() || s.abs() >= 1e-7)
        {
            return None;
        }
        let start = usize::try_from(written.range().0.position.checked_sub(first)?).ok()?;
        let emitted = a
            .get(start.checked_mul(channels)?..)?
            .get(..reference.len() * channels)?;
        if !emitted
            .chunks_exact(channels)
            .zip(reference)
            .all(|(frame, expected)| frame.iter().all(|s| s.to_bits() == expected.to_bits()))
        {
            return None;
        }
        let rate = capture.sample_rate_hz();
        let peak = |samples: &[f32]| samples.iter().fold(0.0_f32, |p, x| p.max(x.abs()));
        let gain = 20. * (peak(pcm) / peak(reference)).log10();
        for channel in 0..channels {
            let input: Vec<_> = pcm
                .chunks_exact(channels)
                .skip(offset)
                .map(|f| f[channel])
                .collect();
            let (delay, bin) = estimate_pilot_delay_with_bin(
                &reference[..SYNC_FRAMES as usize],
                &input,
                rate,
                rate as usize,
            )
            .ok()?;
            bins[channel] = bin;
            if delay.lag_samples.ceil() as usize + reference.len() > input.len() {
                return None;
            }
        }
        if relative && self.prior_bins.is_some_and(|previous| bins != previous) {
            return None; // even one integer sample of change invalidates this series
        }
        let stages = (*pre).conclude(VerdictEvidence {
            trial: take.binding.trial(),
            reached_exact_post: Some(true),
            // Only reached after a separate live, calibrated tap covered the entire span.
            heard_by_other_instance: Some(false),
            peak_gain_db: Some(gain),
        })?;
        let accepted_span = written.range();
        let verdict = if let Some(mark) = take.mark {
            self.repeats
                .as_mut()?
                .accept_repeat(mark, &stages, &written)?;
            self.measured += 1;
            if self.measured == 3 { 2 } else { 1 }
        } else {
            match stages.state() {
                StageState::AwaitingPress(_) if self.accepted < 3 => self.next = Some(stages),
                StageState::Complete if self.accepted == 3 => {
                    self.repeats = Some(ProbeRepeatSeries::after_safety(
                        take.binding,
                        &stages,
                        &self.admission,
                    )?)
                }
                _ => return None,
            }
            1
        };
        if (self.accepted == 6) != (verdict == 2) {
            return None;
        }
        self.prior = Some(accepted_span);
        self.prior_bins = Some(bins);
        self.prior_closed = end;
        self.accepted += 1;
        Some(verdict)
    }
}

/// # Safety
/// JSON points to len readable UTF-8 bytes. Single non-RT owner of the result.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_create(
    json: *const u8,
    len: usize,
    plan: u64,
    epoch: u64,
    pair: u64,
    pre: u64,
    post: u64,
) -> *mut Session {
    // A panic must not cross the C ABI; it reads as the same failure value.
    catch_unwind(AssertUnwindSafe(|| {
        if json.is_null() || !(1..=32768).contains(&len) {
            return ptr::null_mut();
        }
        let data = unsafe { slice::from_raw_parts(json, len) };
        serde_json::from_slice(data)
            .ok()
            .and_then(|v| {
                create(
                    &v,
                    Route {
                        plan,
                        prepare_epoch: epoch,
                        exact_pair: pair,
                    },
                    [pre, post],
                )
            })
            .map_or(ptr::null_mut(), |s| Box::into_raw(Box::new(s)))
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// Live exclusively owned session. Caller owns the returned trial.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_prepare(
    s: *mut Session,
    id: u64,
) -> *mut KirinSignalTrialOwner {
    // A panic must not cross the C ABI; it reads as the same failure value.
    catch_unwind(AssertUnwindSafe(|| {
        unsafe { s.as_mut() }
            .and_then(|s| s.prepare(NonZeroU64::new(id)?))
            .map_or(ptr::null_mut(), Box::into_raw)
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// One non-RT reader. The PCM borrow expires at conclude or destroy.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_poll(
    s: *mut Session,
    data: *mut *const f32,
    count: *mut usize,
    start: *mut i64,
) -> u8 {
    // A panic must not cross the C ABI; it reads as the same failure value.
    catch_unwind(AssertUnwindSafe(|| {
        if data.is_null() || count.is_null() || start.is_null() {
            return 0;
        }
        let Some(take) = unsafe { s.as_mut() }.and_then(|s| s.take.as_mut()) else {
            return 0;
        };
        if take.capture.is_none() {
            match take.reader.poll() {
                PostCapturePoll::Ready(c) => take.capture = Some(c),
                PostCapturePoll::Pending => return 1,
                _ => return 0,
            }
        }
        if let Some((pcm, span)) = take
            .capture
            .as_ref()
            .and_then(|c| c.samples().zip(c.host_span()))
        {
            unsafe {
                *data = pcm.as_ptr();
                *count = pcm.len();
                *start = span.start;
            }
            return 2;
        }
        0
    }))
    .unwrap_or(0)
}

/// # Safety
/// Reclaimed live owner/unique session, two distinct continuous calibrated tap buffers.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_conclude(
    s: *mut Session,
    owner: *mut KirinSignalTrialOwner,
    a: *const f32,
    b: *const f32,
    samples: usize,
    first: i64,
    end: i64,
) -> u8 {
    // A panic must not cross the C ABI; it reads as the same failure value.
    catch_unwind(AssertUnwindSafe(|| {
        if a.is_null() || b.is_null() || ptr::eq(a, b) || !(1..=32_000_000).contains(&samples) {
            return 0;
        }
        let (Some(s), Some(owner)) = (unsafe { s.as_mut() }, unsafe { owner.as_mut() }) else {
            return 0;
        };
        unsafe {
            s.conclude(
                owner,
                slice::from_raw_parts(a, samples),
                slice::from_raw_parts(b, samples),
                first,
                end,
            )
        }
        .unwrap_or(0)
    }))
    .unwrap_or(0)
}

/// # Safety
/// Exactly once after the sole non-RT reader is done.
#[no_mangle]
pub unsafe extern "C" fn kirin_u07q_destroy(s: *mut Session) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !s.is_null() {
            drop(unsafe { Box::from_raw(s) });
        }
    }));
}

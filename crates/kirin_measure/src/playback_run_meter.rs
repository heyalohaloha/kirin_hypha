//! Measurement-worker collection for finite playback runs. Edges and PCM must
//! share the monotonic input-frame coordinate, before any rate conversion.
//! This is not an audio callback and does not publish or serialize results.
use crate::{channel_layout::ChannelLayout, resampler::ResamplerTo48k};
use ebur128::{EbuR128, Mode};

const ANALYSIS_RATE: u32 = 48_000;
const MAX_EDGES: usize = 64;
const ANALYSIS_CHUNK: usize = 1024;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct RunId {
    pub source: u64,
    pub epoch: u64,
    pub seq: u64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Change {
    Start(u32),
    Stop,
    Seek,
    Loop,
    Rate(u32),
    Missing,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Edge {
    /// Offset from the first input frame in this chunk (not a host position).
    pub offset: usize,
    pub change: Change,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Unavailable {
    Missing,
    Unsupported,
    TooShort,
    SilenceOrBelowGate,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FinalizedRun {
    pub id: RunId,
    pub begin: u64,
    pub end: u64,
    pub sample_rate: u32,
    pub measured_frames: u64,
    pub incomplete: bool,
    pub integrated: Option<f64>,
    pub integrated_reason: Option<Unavailable>,
    pub lra: Option<f64>,
    pub lra_reason: Option<Unavailable>,
    pub true_peak: Option<f64>,
    pub true_peak_reason: Option<Unavailable>,
    pub audible_frames: Option<u64>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InputError {
    Misaligned,
    Backward,
    BadEdges,
    TooManyEdges,
    Overflow,
}

pub struct PlaybackRunMeter {
    id: RunId,
    layout: ChannelLayout,
    next: Option<u64>,
    active: Option<Run>,
}

impl PlaybackRunMeter {
    pub fn new(source: u64, epoch: u64, layout: ChannelLayout) -> Self {
        Self {
            id: RunId {
                source,
                epoch,
                seq: 0,
            },
            layout,
            next: None,
            active: None,
        }
    }

    /// Call on the measurement worker. The producer reports metadata drops
    /// with a Missing edge even if audio coordinates remain contiguous.
    /// No work is queued here: finalized runs are delivered in order inline.
    /// Equal offsets are processed in supplied order, before the next sample.
    pub fn consume(
        &mut self,
        first: u64,
        pcm: &[f64],
        edges: &[Edge],
        mut emit: impl FnMut(FinalizedRun),
    ) -> Result<(), InputError> {
        let channels = self.layout.channel_count();
        if channels == 0 || !pcm.len().is_multiple_of(channels) {
            return Err(InputError::Misaligned);
        }
        let frames = pcm.len() / channels;
        let end = first
            .checked_add(frames as u64)
            .ok_or(InputError::Overflow)?;
        if self.next.is_some_and(|next| first < next) {
            return Err(InputError::Backward);
        }
        if edges.len() > MAX_EDGES {
            return Err(InputError::TooManyEdges);
        }
        if edges.iter().any(|edge| edge.offset > frames)
            || edges.windows(2).any(|pair| pair[0].offset > pair[1].offset)
        {
            return Err(InputError::BadEdges);
        }
        self.id
            .seq
            .checked_add(edges.len() as u64)
            .ok_or(InputError::Overflow)?;
        if self.next.is_some_and(|next| first > next) {
            self.missing();
        }
        let mut at = 0;
        for edge in edges {
            self.push(&pcm[at * channels..edge.offset * channels], channels);
            let boundary = first + edge.offset as u64;
            let rate = self.active.as_ref().map(|p| p.rate);
            let next = match edge.change {
                Change::Start(hz) => Some(hz),
                Change::Stop => None,
                Change::Rate(hz) => rate.map(|_| hz),
                Change::Seek | Change::Loop => rate,
                Change::Missing => {
                    self.missing();
                    at = edge.offset;
                    continue;
                }
            };
            if let Some(previous) = self.active.take() {
                emit(previous.finish(boundary, channels));
            }
            if let Some(hz) = next {
                self.id.seq += 1;
                self.active = Some(Run::new(self.id, boundary, hz, self.layout));
            }
            at = edge.offset;
        }
        self.push(&pcm[at * channels..], channels);
        self.next = Some(end);
        Ok(())
    }

    fn missing(&mut self) {
        if let Some(p) = self.active.as_mut() {
            p.failure = Some(Unavailable::Missing);
        }
    }

    fn push(&mut self, pcm: &[f64], channels: usize) {
        if let Some(p) = &mut self.active {
            for chunk in pcm.chunks(ANALYSIS_CHUNK * channels) {
                if p.failure.is_some() {
                    break;
                }
                if chunk.iter().any(|x| !x.is_finite()) {
                    p.failure = Some(Unavailable::Missing);
                    break;
                }
                p.push(chunk, channels);
            }
        }
    }
}

struct Run {
    id: RunId,
    begin: u64,
    rate: u32,
    meter: Option<EbuR128>,
    resampler: Option<ResamplerTo48k>,
    scratch: Vec<f64>,
    measured: u64,
    failure: Option<Unavailable>,
}

impl Run {
    fn new(id: RunId, begin: u64, rate: u32, layout: ChannelLayout) -> Self {
        // Stay within the supported input band of this worker path. A rejected
        // format produces an explicit absent measurement, not synthetic silence.
        let channels = layout.channel_count();
        let mut run = Self {
            id,
            begin,
            rate,
            meter: None,
            resampler: None,
            scratch: Vec::new(),
            measured: 0,
            failure: None,
        };
        if !(8_000..=192_000).contains(&rate) {
            run.failure = Some(Unavailable::Unsupported);
            return run;
        }
        // Bounded histograms keep even an unattended live run from accumulating
        // an unbounded block-history list. This does not alter the main meter.
        let mode = Mode::I | Mode::LRA | Mode::TRUE_PEAK | Mode::HISTOGRAM;
        run.meter = EbuR128::new(channels as u32, ANALYSIS_RATE, mode)
            .ok()
            .and_then(|mut meter| {
                meter.set_channel_map(&layout.loudness_map()).ok()?;
                Some(meter)
            });
        if rate != ANALYSIS_RATE {
            run.resampler = ResamplerTo48k::new(rate, channels).ok();
        }
        if run.meter.is_none() || (rate != ANALYSIS_RATE && run.resampler.is_none()) {
            run.failure = Some(Unavailable::Unsupported);
        }
        run
    }

    fn push(&mut self, pcm: &[f64], channels: usize) {
        if let (Some(meter), Some(resampler)) = (&mut self.meter, &mut self.resampler) {
            self.scratch.clear();
            if resampler.process(pcm, &mut self.scratch).is_err()
                || feed(meter, &self.scratch, channels, &mut self.measured).is_err()
            {
                self.failure = Some(Unavailable::Missing);
            }
        } else if let Some(meter) = &mut self.meter {
            if feed(meter, pcm, channels, &mut self.measured).is_err() {
                self.failure = Some(Unavailable::Missing);
            }
        }
    }

    fn finish(mut self, end: u64, channels: usize) -> FinalizedRun {
        if self.failure.is_none() {
            if let (Some(meter), Some(resampler)) = (&mut self.meter, &mut self.resampler) {
                self.scratch.clear();
                if resampler.finish(&mut self.scratch).is_err()
                    || feed(meter, &self.scratch, channels, &mut self.measured).is_err()
                {
                    self.failure = Some(Unavailable::Missing);
                }
            }
        }

        let read = |minimum, fallback, value: Option<f64>| {
            if let Some(reason) = self.failure {
                return (None, Some(reason));
            }
            if self.measured < minimum {
                return (None, Some(Unavailable::TooShort));
            }
            let value = value.filter(|value| value.is_finite());
            (value, value.is_none().then_some(fallback))
        };
        let meter = self.meter.as_ref();
        let gated = Unavailable::SilenceOrBelowGate;
        let (integrated, integrated_reason) = read(
            u64::from(ANALYSIS_RATE) * 4 / 10,
            if crate::engine::metric_rate_supported(self.rate, crate::engine::RateMetric::Loudness)
            {
                gated
            } else {
                Unavailable::Unsupported
            },
            meter
                .filter(|_| {
                    crate::engine::metric_rate_supported(
                        self.rate,
                        crate::engine::RateMetric::Loudness,
                    )
                })
                .and_then(|m| m.loudness_global().ok()),
        );
        let (lra, lra_reason) = read(
            u64::from(ANALYSIS_RATE) * 3,
            gated,
            meter
                .filter(|m| m.has_loudness_range())
                .and_then(|m| m.loudness_range().ok()),
        );
        let (true_peak, true_peak_reason) = read(
            1,
            if crate::engine::true_peak_rate_supported(self.rate) {
                gated
            } else {
                Unavailable::Unsupported
            },
            meter
                .filter(|_| crate::engine::true_peak_rate_supported(self.rate))
                .and_then(|m| {
                    (0..channels as u32)
                        .filter_map(|c| m.true_peak(c).ok())
                        .filter(|v| *v > 0.0)
                        .reduce(f64::max)
                        .map(|v| 20.0 * v.log10())
                }),
        );
        FinalizedRun {
            id: self.id,
            begin: self.begin,
            end,
            sample_rate: self.rate,
            measured_frames: self.measured,
            incomplete: self.failure.is_some(),
            integrated,
            integrated_reason,
            lra,
            lra_reason,
            true_peak,
            true_peak_reason,
            audible_frames: None,
        }
    }
}

fn feed(
    meter: &mut EbuR128,
    pcm: &[f64],
    channels: usize,
    count: &mut u64,
) -> Result<(), ebur128::Error> {
    if !pcm.is_empty() {
        meter.add_frames_f64(pcm)?;
        *count += (pcm.len() / channels) as u64;
    }
    Ok(())
}

#[cfg(test)]
#[path = "playback_run_meter_tests.rs"]
mod contract;

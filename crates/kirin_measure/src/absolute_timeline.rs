//! POST-only absolute observation timeline for the optional Analysis page.
//!
//! LUFS-M and recent True Peak use the same `MeasureEngine` implementation as Watch. Sharpness
//! uses the established continuous Phase D path. All three are joined inside one exact 100 ms
//! host-presentation aperture; this display state never replaces Watch, Record, or plugin_data.

use std::collections::VecDeque;
use std::fmt;

use crate::absolute_level::{AbsoluteLevelAnalyzer, AbsoluteLevelFrame};
use crate::perceptual::{PerceptualError, SharpnessContinuousAnalyzer};
use crate::spectrum::SpectrumChannelMode;

pub const ABSOLUTE_SCHEMA_VERSION: u16 = 1;
pub const ABSOLUTE_PRESENTATION_HZ: u32 = 10;
pub const ABSOLUTE_TIMELINE_CAPACITY: usize = 64;
pub const ABSOLUTE_HISTORY_SECONDS: i64 = 6;
pub(crate) const RUN_GRACE: std::time::Duration = std::time::Duration::from_millis(700);
const JOIN_CAPACITY: usize = 16;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct AbsoluteFrame {
    pub schema_version: u16,
    pub sample_rate: u32,
    pub aperture_samples: u32,
    pub presentation_end_samples: i64,
    pub state_epoch_samples: i64,
    pub generation: u64,
    pub channels: u8,
    pub lufs_m: Option<f64>,
    pub true_peak: Option<f64>,
    pub sharpness: Option<f64>,
    pub psb: Option<crate::phase_d::display::PsbShares>,
}

impl AbsoluteFrame {
    pub fn is_valid(&self) -> bool {
        self.schema_version == ABSOLUTE_SCHEMA_VERSION
            && self.sample_rate >= 8_000
            && self.aperture_samples > 0
            && self.presentation_end_samples > self.state_epoch_samples
            && self.generation != 0
            && (1..=2).contains(&self.channels)
            && self.sharpness.is_some()
            && [self.lufs_m, self.true_peak, self.sharpness]
                .into_iter()
                .flatten()
                .all(f64::is_finite)
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct AbsoluteTimeline {
    pub run_id: u32, // Worker-issued display identity, independent of selection generation.
    pub(crate) handoff: Option<(std::time::Instant, u32)>,
    frames: VecDeque<AbsoluteFrame>,
}

impl Default for AbsoluteTimeline {
    fn default() -> Self {
        Self {
            run_id: 0,
            handoff: None,
            frames: VecDeque::with_capacity(ABSOLUTE_TIMELINE_CAPACITY),
        }
    }
}

impl AbsoluteTimeline {
    pub fn push(&mut self, frame: AbsoluteFrame) -> bool {
        if !frame.is_valid() {
            return false;
        }
        if let Some(newest) = self.frames.back() {
            if !same_format(newest, &frame) {
                self.frames.clear();
            } else if frame.presentation_end_samples <= newest.presentation_end_samples {
                // A new state epoch moving backwards is a confirmed transport boundary. A
                // duplicate or stale result inside the same epoch must never replace truth that
                // has already been published.
                if frame.presentation_end_samples < newest.presentation_end_samples
                    && (frame.state_epoch_samples != newest.state_epoch_samples
                        || frame.generation != newest.generation)
                {
                    self.frames.clear();
                } else {
                    return false;
                }
            } else {
                let history_samples =
                    u64::from(frame.sample_rate) * ABSOLUTE_HISTORY_SECONDS as u64;
                if frame
                    .presentation_end_samples
                    .abs_diff(newest.presentation_end_samples)
                    >= history_samples
                {
                    self.frames.clear();
                }
            }
        }
        if self.frames.len() == ABSOLUTE_TIMELINE_CAPACITY {
            self.frames.pop_front();
        }
        self.frames.push_back(frame);
        let history_samples = u64::from(frame.sample_rate) * ABSOLUTE_HISTORY_SECONDS as u64;
        while self.frames.front().is_some_and(|oldest| {
            frame
                .presentation_end_samples
                .abs_diff(oldest.presentation_end_samples)
                > history_samples
        }) {
            self.frames.pop_front();
        }
        true
    }

    pub fn newest(&self) -> Option<&AbsoluteFrame> {
        self.frames.back()
    }

    pub fn frames(&self) -> impl DoubleEndedIterator<Item = &AbsoluteFrame> + ExactSizeIterator {
        self.frames.iter()
    }

    /// Local display timing only, never part of a measured frame or Watch packet.
    pub fn handoff_age(&self) -> Option<(std::time::Duration, u32)> {
        self.handoff.map(|(at, run)| (at.elapsed(), run))
    }

    pub fn clear(&mut self) {
        self.handoff = None;
        self.frames.clear();
    }
}

fn same_format(left: &AbsoluteFrame, right: &AbsoluteFrame) -> bool {
    left.schema_version == right.schema_version
        && left.sample_rate == right.sample_rate
        && left.aperture_samples == right.aperture_samples
        && left.channels == right.channels
}

#[derive(Debug)]
pub enum AbsoluteError {
    InvalidFormat,
    WrongApertureLength,
    InvalidEpoch,
    CoreUnavailable,
    Perceptual(PerceptualError),
}

impl fmt::Display for AbsoluteError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(match self {
            Self::InvalidFormat => "invalid absolute observation format",
            Self::WrongApertureLength => "absolute observation requires one exact 100 ms aperture",
            Self::InvalidEpoch => "absolute observation endpoint is outside its state epoch",
            Self::CoreUnavailable => "absolute observation core produced no frame",
            Self::Perceptual(_) => "absolute Sharpness observation failed",
        })
    }
}

impl std::error::Error for AbsoluteError {}

impl From<PerceptualError> for AbsoluteError {
    fn from(error: PerceptualError) -> Self {
        Self::Perceptual(error)
    }
}

pub struct AbsoluteContinuousAnalyzer {
    sample_rate: u32,
    channels: usize,
    aperture_samples: usize,
    core: AbsoluteLevelAnalyzer,
    sharpness: SharpnessContinuousAnalyzer,
    pending_core: VecDeque<(i64, AbsoluteLevelFrame)>,
    output_frames: Vec<AbsoluteFrame>,
    state_epoch_samples: Option<i64>,
    gap_epoch: Option<i64>,
    last_aperture_end: Option<i64>,
}

impl AbsoluteContinuousAnalyzer {
    pub fn new(sample_rate: u32, channels: usize) -> Result<Self, AbsoluteError> {
        if !(8_000..=384_000).contains(&sample_rate)
            || !sample_rate.is_multiple_of(ABSOLUTE_PRESENTATION_HZ)
            || !(1..=2).contains(&channels)
        {
            return Err(AbsoluteError::InvalidFormat);
        }
        let aperture_samples = (sample_rate / ABSOLUTE_PRESENTATION_HZ) as usize;
        // The guard above is what makes a count enough to name a layout here.
        let layout = crate::channel_layout::ChannelLayout::mono_or_stereo_by_count(channels)
            .ok_or(AbsoluteError::InvalidFormat)?;
        Ok(Self {
            sample_rate,
            channels,
            aperture_samples,
            core: AbsoluteLevelAnalyzer::new(sample_rate, layout)
                .map_err(|_| AbsoluteError::CoreUnavailable)?,
            sharpness: SharpnessContinuousAnalyzer::new(sample_rate, channels)?,
            pending_core: VecDeque::with_capacity(JOIN_CAPACITY),
            output_frames: Vec::with_capacity(2),
            state_epoch_samples: None,
            gap_epoch: None,
            last_aperture_end: None,
        })
    }

    pub fn aperture_samples(&self) -> usize {
        self.aperture_samples
    }

    pub fn reset_at_epoch(&mut self, epoch: i64) -> Result<(), AbsoluteError> {
        if epoch.rem_euclid(self.aperture_samples as i64) != 0 {
            return Err(AbsoluteError::InvalidEpoch);
        }
        self.core.reset();
        self.sharpness.reset_at_epoch(epoch)?;
        self.pending_core.clear();
        self.output_frames.clear();
        self.state_epoch_samples = Some(epoch);
        self.gap_epoch = None;
        self.last_aperture_end = Some(epoch);
        Ok(())
    }

    pub fn analyze_aperture(
        &mut self,
        interleaved: &[f32],
        presentation_end_samples: i64,
        generation: u64,
    ) -> Result<&[AbsoluteFrame], AbsoluteError> {
        let mut epoch = self
            .state_epoch_samples
            .ok_or(AbsoluteError::InvalidEpoch)?;
        if generation == 0
            || presentation_end_samples <= epoch
            || presentation_end_samples.rem_euclid(self.aperture_samples as i64) != 0
        {
            return Err(AbsoluteError::InvalidEpoch);
        }
        let start = presentation_end_samples - self.aperture_samples as i64;
        if self.last_aperture_end.is_some_and(|end| start < end) {
            return Err(AbsoluteError::InvalidEpoch);
        }
        if self.last_aperture_end.is_some_and(|end| start > end) {
            self.reset_at_epoch(start)?;
            self.gap_epoch = Some(start);
            epoch = start;
        }
        if interleaved.len() != self.aperture_samples * self.channels {
            self.reset_at_epoch(presentation_end_samples)?;
            self.gap_epoch = Some(presentation_end_samples);
            return Err(AbsoluteError::WrongApertureLength);
        }
        let mut core = match self.core.analyze(interleaved) {
            Ok(frame) => frame,
            Err(()) => {
                self.reset_at_epoch(presentation_end_samples)?;
                self.gap_epoch = Some(presentation_end_samples);
                return Err(AbsoluteError::CoreUnavailable);
            }
        };
        if self.gap_epoch.is_some_and(|origin| {
            presentation_end_samples.saturating_sub(origin) < 4 * self.aperture_samples as i64
        }) {
            core.lufs_m = None;
            core.true_peak = None;
        }
        if self.pending_core.len() == JOIN_CAPACITY {
            self.pending_core.pop_front();
        }
        self.pending_core
            .push_back((presentation_end_samples, core));
        // A failed perceptual aperture leaves the last accepted endpoint unchanged;
        // the next forward aperture will therefore cut before analysis.
        let sharp_frames = self.sharpness.analyze_aperture(
            interleaved,
            SpectrumChannelMode::Lr,
            presentation_end_samples,
            generation,
        )?;
        self.last_aperture_end = Some(presentation_end_samples);
        self.output_frames.clear();
        for sharp in sharp_frames {
            let Some(index) = self
                .pending_core
                .iter()
                .position(|(endpoint, _)| *endpoint == sharp.presentation_end_samples)
            else {
                continue;
            };
            let (_, core) = self.pending_core.remove(index).expect("matched core frame");
            self.output_frames.push(AbsoluteFrame {
                schema_version: ABSOLUTE_SCHEMA_VERSION,
                sample_rate: self.sample_rate,
                aperture_samples: self.aperture_samples as u32,
                presentation_end_samples: sharp.presentation_end_samples,
                state_epoch_samples: epoch,
                generation,
                channels: self.channels as u8,
                lufs_m: core.lufs_m,
                true_peak: core.true_peak,
                sharpness: Some(sharp.sharpness),
                psb: sharp.psb,
            });
        }
        while self.pending_core.front().is_some_and(|(endpoint, _)| {
            *endpoint < presentation_end_samples.saturating_sub(8 * self.aperture_samples as i64)
        }) {
            self.pending_core.pop_front();
        }
        Ok(self.output_frames())
    }

    pub(super) fn output_frames(&self) -> &[AbsoluteFrame] {
        &self.output_frames
    }
}

#[cfg(test)]
#[path = "absolute_timeline_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "absolute_timeline_gap_tests.rs"]
mod gap_tests;

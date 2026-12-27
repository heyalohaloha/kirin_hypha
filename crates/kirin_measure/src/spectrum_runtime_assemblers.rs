use crate::absolute_timeline::{
    AbsoluteContinuousAnalyzer, AbsoluteFrame, ABSOLUTE_HISTORY_SECONDS,
};
use crate::pass_facts::HeardAt;
use crate::perceptual::{PerceptualFrame, SharpnessContinuousAnalyzer};
use crate::spectrum::{
    SpectrumAnalyzer, SpectrumChannelMode, SpectrumFrame, SPECTRUM_PRESENTATION_HZ,
};
use crate::spectrum_runtime::SpectrumLapOrigin;
use crate::MidSideSpectrumFrame;

/// Local worker observation of the last rollback. The end is in project
/// coordinates: a loop need not start at zero or end on the FFT grid.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct SpectrumCycle {
    pub(crate) samples: u64,
    pub(crate) end: i64,
}

pub(super) struct SpectrumAssembler {
    analyzer: SpectrumAnalyzer,
    channels: usize,
    cadence_samples: i64,
    window_size: usize,
    left: Vec<f32>,
    right: Vec<f32>,
    ordered_left: Vec<f32>,
    ordered_right: Vec<f32>,
    write_index: usize,
    filled: usize,
    next_position: Option<i64>,
    generation: u64,
    continuity: u64,
    transport_lap: u64,
    pub(super) cycle: Option<SpectrumCycle>,
    lap_origin: uuid::Uuid,
    lap_origin_epoch: u64,
    /// Where the block being consumed starts, and when its first frame arrived.
    heard: Option<(i64, HeardAt)>,
}

impl SpectrumAssembler {
    pub(super) fn new(analyzer: SpectrumAnalyzer, channels: usize) -> Self {
        let cadence_samples = i64::from(analyzer.sample_rate() / SPECTRUM_PRESENTATION_HZ);
        let window_size = analyzer.aperture_samples();
        let right_window_size = if channels == 2 { window_size } else { 0 };
        Self {
            analyzer,
            channels,
            cadence_samples,
            window_size,
            left: vec![0.0; window_size],
            right: vec![0.0; right_window_size],
            ordered_left: vec![0.0; window_size],
            ordered_right: vec![0.0; right_window_size],
            write_index: 0,
            filled: 0,
            next_position: None,
            generation: 0,
            continuity: crate::spectrum_mid_side::next_mid_side_continuity(),
            transport_lap: 0,
            cycle: None,
            lap_origin: uuid::Uuid::new_v4(),
            lap_origin_epoch: crate::spectrum_mid_side::next_mid_side_continuity(),
            heard: None,
        }
    }

    pub(super) fn note_heard(&mut self, start: i64, heard: Option<HeardAt>) {
        self.heard = heard.map(|heard| (start, heard));
    }

    /// When the last sample of a window ending inside the current block arrived.
    pub(super) fn heard_ns(&self, end: i64) -> Option<u64> {
        let (start, heard) = self.heard?;
        let frames = u64::try_from(end.checked_sub(start)?).ok()?;
        Some(heard.after(frames)?.ns)
    }

    pub(super) fn segment(&self) -> u64 {
        self.continuity
    }

    pub(super) fn transport_lap(&self) -> u64 {
        self.transport_lap
    }

    pub(super) fn lap_origin(&self) -> SpectrumLapOrigin {
        SpectrumLapOrigin {
            origin: self.lap_origin,
            lap: self.transport_lap,
        }
    }

    pub(super) fn lap_origin_epoch(&self) -> u64 {
        self.lap_origin_epoch
    }

    pub(super) fn window_is_short(&self) -> bool {
        self.filled < self.window_size
    }

    pub(super) fn forward_gap(&self, start: i64, generation: u64) -> bool {
        self.generation == generation && self.next_position.is_some_and(|next| start > next)
    }

    pub(super) fn begin_block(&mut self, start: i64, generation: u64) -> bool {
        if generation == 0 {
            self.reset();
            return false;
        }
        if self.generation != generation {
            self.reset();
            self.generation = generation;
        } else if let Some(previous) = self.next_position.filter(|&next| next != start) {
            if start < previous {
                self.reset_window();
                self.cycle = Some(SpectrumCycle {
                    samples: previous.abs_diff(start),
                    end: previous,
                });
                self.transport_lap = self.transport_lap.saturating_add(1);
            } else {
                self.reset();
            }
            self.generation = generation;
        }
        self.next_position = Some(start);
        true
    }

    pub(super) fn push_frame(
        &mut self,
        left: f32,
        right: Option<f32>,
        channel_mode: SpectrumChannelMode,
    ) -> Option<SpectrumFrame> {
        let end = self.push_sample(left, right)?;
        self.analyze_spectrum(end, channel_mode)
    }

    pub(super) fn push_mid_side_frame(
        &mut self,
        left: f32,
        right: Option<f32>,
    ) -> Option<MidSideSpectrumFrame> {
        let end = self.push_sample(left, right)?;
        if self.channels != 2 {
            return None;
        }
        let mid = self.analyze_spectrum(end, SpectrumChannelMode::Mid)?;
        let side = self.analyze_spectrum(end, SpectrumChannelMode::Side)?;
        let mut frame = MidSideSpectrumFrame::from_frames(mid, side)?;
        frame.continuity = self.continuity;
        Some(frame)
    }

    fn analyze_spectrum(&mut self, end: i64, mode: SpectrumChannelMode) -> Option<SpectrumFrame> {
        let right = (self.channels == 2).then_some(self.ordered_right.as_slice());
        self.analyzer
            .analyze_mode(&self.ordered_left, right, mode, end, self.generation)
            .ok()
    }

    fn push_sample(&mut self, left: f32, right: Option<f32>) -> Option<i64> {
        let position = self.next_position?;
        let end = position.checked_add(1);
        if end.is_none()
            || !left.is_finite()
            || (self.channels == 2 && right.is_none())
            || right.is_some_and(|value| !value.is_finite())
        {
            self.reset();
            return None;
        }
        let end = end?;
        self.left[self.write_index] = left;
        if let Some(right) = right.filter(|_| self.channels == 2) {
            self.right[self.write_index] = right;
        }
        self.write_index = (self.write_index + 1) % self.window_size;
        self.filled = self.filled.saturating_add(1).min(self.window_size);
        self.next_position = Some(end);
        if self.filled != self.window_size || end.rem_euclid(self.cadence_samples) != 0 {
            return None;
        }
        copy_ordered(&self.left, self.write_index, &mut self.ordered_left);
        if self.channels == 2 {
            copy_ordered(&self.right, self.write_index, &mut self.ordered_right);
        }
        Some(end)
    }

    pub(super) fn reset(&mut self) {
        self.reset_window();
        self.transport_lap = 0;
        self.cycle = None;
        self.lap_origin = uuid::Uuid::new_v4();
        self.lap_origin_epoch = self.continuity;
    }

    fn reset_window(&mut self) {
        self.continuity = crate::spectrum_mid_side::next_mid_side_continuity();
        self.write_index = 0;
        self.filled = 0;
        self.next_position = None;
        self.generation = 0;
    }
}

fn copy_ordered(source: &[f32], start: usize, destination: &mut [f32]) {
    let tail = source.len() - start;
    destination[..tail].copy_from_slice(&source[start..]);
    destination[tail..].copy_from_slice(&source[..start]);
}

pub(super) struct PerceptualAssembler {
    analyzer: SharpnessContinuousAnalyzer,
    channels: usize,
    aperture_samples: i64,
    samples: Vec<f32>,
    collecting: bool,
    next_position: Option<i64>,
    generation: u64,
    state_epoch_samples: Option<i64>,
    sequence_started: bool,
    rearm_required: bool,
}

pub(super) struct AbsoluteAssembler {
    analyzer: AbsoluteContinuousAnalyzer,
    channels: usize,
    aperture_samples: i64,
    samples: Vec<f32>,
    collecting: bool,
    next_position: Option<i64>,
    aligned_start: Option<i64>,
    state_epoch: Option<i64>,
    generation: u64,
    history_reset_required: bool,
}

impl AbsoluteAssembler {
    pub(super) fn new(sample_rate: u32, channels: usize) -> Result<Self, crate::AbsoluteError> {
        let analyzer = AbsoluteContinuousAnalyzer::new(sample_rate, channels)?;
        let aperture_samples = analyzer.aperture_samples() as i64;
        Ok(Self {
            analyzer,
            channels,
            aperture_samples,
            samples: Vec::with_capacity(aperture_samples as usize * channels),
            collecting: false,
            next_position: None,
            aligned_start: None,
            state_epoch: None,
            generation: 0,
            history_reset_required: false,
        })
    }

    pub(super) fn forward_gap(&self, start: i64, generation: u64) -> bool {
        self.generation == generation && self.next_position.is_some_and(|next| start > next)
    }

    pub(super) fn begin_block(&mut self, start: i64, generation: u64) -> bool {
        if generation == 0 {
            self.reset();
            return false;
        }
        if self.generation != generation || self.next_position.is_some_and(|next| next != start) {
            let history_samples = self.aperture_samples
                * i64::from(crate::absolute_timeline::ABSOLUTE_PRESENTATION_HZ)
                * ABSOLUTE_HISTORY_SECONDS;
            let history_reset_required = self.next_position.is_some_and(|expected| {
                start < expected || start.saturating_sub(expected) >= history_samples
            });
            self.reset();
            self.generation = generation;
            // A short forward miss is an observation gap, not permission to erase already
            // verified history. Backwards transport and a gap spanning the complete six-second
            // field start a new run immediately.
            self.history_reset_required = history_reset_required;
            self.aligned_start = start
                .checked_add(self.aperture_samples - 1)
                .map(|value| value - value.rem_euclid(self.aperture_samples));
        }
        self.next_position = Some(start);
        self.aligned_start.is_some()
    }

    pub(super) fn take_history_reset_required(&mut self) -> bool {
        std::mem::take(&mut self.history_reset_required)
    }

    pub(super) fn push_frame(&mut self, left: f32, right: Option<f32>) -> Option<&[AbsoluteFrame]> {
        let start = self.next_position?;
        let end = start.checked_add(1)?;
        self.next_position = Some(end);
        let aligned_start = self.aligned_start?;
        if start < aligned_start {
            return None;
        }
        if !self.collecting {
            if start != aligned_start && start.rem_euclid(self.aperture_samples) != 0 {
                self.reset();
                return None;
            }
            if self.state_epoch.is_none() {
                if self.analyzer.reset_at_epoch(start).is_err() {
                    self.reset();
                    return None;
                }
                self.state_epoch = Some(start);
            }
            self.samples.clear();
            self.collecting = true;
        }
        if !left.is_finite() || right.is_some_and(|sample| !sample.is_finite()) {
            self.reset();
            return None;
        }
        self.samples.push(left);
        if self.channels == 2 {
            let Some(right) = right else {
                self.reset();
                return None;
            };
            self.samples.push(right);
        }
        if end.rem_euclid(self.aperture_samples) != 0
            || self.samples.len() != self.aperture_samples as usize * self.channels
        {
            return None;
        }
        self.collecting = false;
        self.aligned_start = Some(end);
        if self
            .analyzer
            .analyze_aperture(&self.samples, end, self.generation)
            .is_err()
        {
            // LUFS/TP and SHARP can have advanced different parts of the
            // failed observation. Require a fresh common aperture epoch.
            self.reset();
            return None;
        }
        Some(self.analyzer.output_frames())
    }

    pub(super) fn reset(&mut self) {
        self.samples.clear();
        self.collecting = false;
        self.next_position = None;
        self.aligned_start = None;
        self.state_epoch = None;
        self.generation = 0;
        self.history_reset_required = false;
    }
}

impl PerceptualAssembler {
    pub(super) fn new(sample_rate: u32, channels: usize) -> Result<Self, crate::PerceptualError> {
        let analyzer = SharpnessContinuousAnalyzer::new(sample_rate, channels)?;
        let aperture_samples = analyzer.aperture_samples() as i64;
        Ok(Self {
            analyzer,
            channels,
            aperture_samples,
            samples: Vec::with_capacity(aperture_samples as usize * channels),
            collecting: false,
            next_position: None,
            generation: 0,
            state_epoch_samples: None,
            sequence_started: false,
            rearm_required: false,
        })
    }

    pub(super) fn begin_block(
        &mut self,
        start: i64,
        generation: u64,
        state_epoch_samples: Option<i64>,
    ) -> bool {
        let Some(state_epoch_samples) = state_epoch_samples else {
            self.reset();
            return false;
        };
        if generation == 0 {
            self.reset();
            return false;
        }
        if self.generation != generation || self.state_epoch_samples != Some(state_epoch_samples) {
            self.reset();
            if self.analyzer.reset_at_epoch(state_epoch_samples).is_err() {
                return false;
            }
            self.generation = generation;
            self.state_epoch_samples = Some(state_epoch_samples);
        } else if self.next_position.is_some_and(|next| next != start) {
            self.reset();
            self.rearm_required = true;
            return false;
        }
        self.next_position = Some(start);
        true
    }

    pub(super) fn push_frame(
        &mut self,
        left: f32,
        right: Option<f32>,
        channel_mode: SpectrumChannelMode,
    ) -> Option<&[PerceptualFrame]> {
        let start = self.next_position?;
        let end = start.checked_add(1)?;
        self.next_position = Some(end);
        if !self.collecting {
            let epoch = self.state_epoch_samples?;
            if !self.sequence_started {
                if start < epoch {
                    return None;
                }
                if start != epoch {
                    self.reset();
                    self.rearm_required = true;
                    return None;
                }
                self.sequence_started = true;
            } else if start.rem_euclid(self.aperture_samples) != 0 {
                self.reset();
                self.rearm_required = true;
                return None;
            }
            self.samples.clear();
            self.collecting = true;
        }
        if !left.is_finite() || right.is_some_and(|sample| !sample.is_finite()) {
            self.reset();
            self.rearm_required = true;
            return None;
        }
        self.samples.push(left);
        if self.channels == 2 {
            let Some(right) = right else {
                self.reset();
                self.rearm_required = true;
                return None;
            };
            self.samples.push(right);
        }
        if end.rem_euclid(self.aperture_samples) != 0
            || self.samples.len() != self.aperture_samples as usize * self.channels
        {
            return None;
        }
        self.collecting = false;
        if self
            .analyzer
            .analyze_aperture(&self.samples, channel_mode, end, self.generation)
            .is_err()
        {
            self.reset();
            self.rearm_required = true;
            return None;
        }
        Some(self.analyzer.output_frames())
    }

    pub(super) fn take_rearm_required(&mut self) -> bool {
        std::mem::take(&mut self.rearm_required)
    }

    pub(super) fn reset(&mut self) {
        self.samples.clear();
        self.collecting = false;
        self.next_position = None;
        self.generation = 0;
        self.state_epoch_samples = None;
        self.sequence_started = false;
        self.rearm_required = false;
    }
}

#[cfg(test)]
mod tests;

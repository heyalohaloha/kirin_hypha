use crate::meter_history::{Mean, MeanKind, MetricMode, METER_HISTORY_CHANNELS};
use crate::{MeterHistoryEntry, MeterHistoryRange, MeterHistoryResolution};

/// A TIME export bucket cannot represent its exact observation/finite counts in the ABI.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct TimeHistoryCountOverflow;

#[derive(Default)]
struct RangeAggregate {
    min: Option<f64>,
    max: Option<f64>,
    mean: Mean,
}

impl RangeAggregate {
    fn push(&mut self, range: MeterHistoryRange, weight: u16, kind: MeanKind) {
        if let Some(value) = range.min.filter(|value| value.is_finite()) {
            self.min = Some(self.min.map_or(value, |current| current.min(value)));
        }
        if let Some(value) = range.max.filter(|value| value.is_finite()) {
            self.max = Some(self.max.map_or(value, |current| current.max(value)));
        }
        let selected = match kind {
            MeanKind::Maximum => range.max,
            _ => range.mean,
        };
        if let Some(value) = selected.filter(|value| value.is_finite()) {
            self.mean.push(value, weight, kind);
        }
    }

    fn finish(self, kind: MeanKind) -> MeterHistoryRange {
        MeterHistoryRange {
            min: self.min,
            max: self.max,
            mean: self.mean.finish(kind),
        }
    }
}

struct EntryAggregate {
    mode: MetricMode,
    first: MeterHistoryEntry,
    observations: u32,
    valid_count: [u16; 5],
    counts_overflow: bool,
    clip_event_count: [u32; METER_HISTORY_CHANNELS],
    lufs_m: RangeAggregate,
    lufs_s: RangeAggregate,
    true_peak: RangeAggregate,
    correlation: RangeAggregate,
    psr: RangeAggregate,
}

impl EntryAggregate {
    fn new(point: MeterHistoryEntry, mode: MetricMode) -> Self {
        let mut result = Self {
            mode,
            first: point,
            observations: 0,
            valid_count: [0; 5],
            counts_overflow: false,
            clip_event_count: [0; METER_HISTORY_CHANNELS],
            lufs_m: RangeAggregate::default(),
            lufs_s: RangeAggregate::default(),
            true_peak: RangeAggregate::default(),
            correlation: RangeAggregate::default(),
            psr: RangeAggregate::default(),
        };
        result.push(point);
        result
    }

    fn push(&mut self, point: MeterHistoryEntry) {
        self.counts_overflow |= self
            .observations
            .checked_add(u32::from(point.observation_count.max(1)))
            .is_none();
        self.observations = self
            .observations
            .saturating_add(u32::from(point.observation_count.max(1)));
        self.first.last_observed_frames = point.last_observed_frames;
        self.first.last_timeline_endpoint_samples = point.last_timeline_endpoint_samples;
        if self.first.segment_id != point.segment_id {
            self.first.segment_id = 0;
            self.first.connects_previous = false;
        }
        for (total, count) in self.clip_event_count.iter_mut().zip(point.clip_event_count) {
            *total = total.saturating_add(count);
        }
        for (total, count) in self.valid_count.iter_mut().zip(point.valid_count) {
            self.counts_overflow |= total.checked_add(count).is_none();
            *total = total.saturating_add(count);
        }
        // Every metric uses its own valid count. Missing observations never
        // borrow a denominator from another metric or an occupied slot.
        let weights = point.valid_count;
        self.lufs_m
            .push(point.lufs_m, weights[0], self.mode.kinds()[0]);
        self.lufs_s
            .push(point.lufs_s, weights[1], self.mode.kinds()[1]);
        self.true_peak
            .push(point.true_peak, weights[2], self.mode.kinds()[2]);
        self.correlation
            .push(point.correlation, weights[3], self.mode.kinds()[3]);
        self.psr.push(point.psr, weights[4], self.mode.kinds()[4]);
    }

    fn finish(mut self, resolution: MeterHistoryResolution) -> MeterHistoryEntry {
        self.first.resolution = resolution;
        self.first.observation_count = self.observations.min(u32::from(u16::MAX)) as u16;
        self.first.clip_event_count = self.clip_event_count;
        self.first.valid_count = self.valid_count;
        self.first.lufs_m = self.lufs_m.finish(self.mode.kinds()[0]);
        self.first.lufs_s = self.lufs_s.finish(self.mode.kinds()[1]);
        self.first.true_peak = self.true_peak.finish(self.mode.kinds()[2]);
        self.first.correlation = self.correlation.finish(self.mode.kinds()[3]);
        self.first.psr = self.psr.finish(self.mode.kinds()[4]);
        self.first
    }

    fn finish_checked(
        self,
        resolution: MeterHistoryResolution,
    ) -> Result<MeterHistoryEntry, TimeHistoryCountOverflow> {
        if self.counts_overflow || self.observations > u32::from(u16::MAX) {
            return Err(TimeHistoryCountOverflow);
        }
        Ok(self.finish(resolution))
    }
}

pub(crate) fn decimate_history_mode(
    points: impl Iterator<Item = MeterHistoryEntry>,
    available: usize,
    max_output: usize,
    resolution: MeterHistoryResolution,
    mode: MetricMode,
) -> Vec<MeterHistoryEntry> {
    // Legacy history keeps its established saturating-count behavior.
    decimate_history_impl(points, available, max_output, resolution, false, mode)
        .expect("legacy decimation never rejects count saturation")
}

pub(crate) fn checked_decimate_history_mode(
    points: impl Iterator<Item = MeterHistoryEntry>,
    available: usize,
    max_output: usize,
    resolution: MeterHistoryResolution,
    mode: MetricMode,
) -> Result<Vec<MeterHistoryEntry>, TimeHistoryCountOverflow> {
    decimate_history_impl(points, available, max_output, resolution, true, mode)
}

fn decimate_history_impl(
    points: impl Iterator<Item = MeterHistoryEntry>,
    available: usize,
    max_output: usize,
    resolution: MeterHistoryResolution,
    checked_counts: bool,
    mode: MetricMode,
) -> Result<Vec<MeterHistoryEntry>, TimeHistoryCountOverflow> {
    if max_output == 0 || available == 0 {
        return Ok(Vec::new());
    }
    if checked_counts && available <= max_output {
        // The general allocator would retain every run and give every row
        // its own bucket. Keep its exact normalization/overflow policy
        // without a temporary copy or a scan of every run for each row.
        return points
            .take(available)
            .map(|point| EntryAggregate::new(point, mode).finish_checked(resolution))
            .collect();
    }
    let points: Vec<_> = points.take(available).collect();
    if points.is_empty() {
        return Ok(Vec::new());
    }

    fn run_ranges(points: &[MeterHistoryEntry], time_segments: bool) -> Vec<(usize, usize)> {
        let mut ranges = Vec::new();
        let mut start = 0usize;
        for index in 1..points.len() {
            if points[index].generation != points[start].generation
                || points[index].run_id != points[start].run_id
                || (time_segments
                    && (points[index].measurement_epoch != points[start].measurement_epoch
                        || points[index].segment_id != points[start].segment_id))
            {
                ranges.push((start, index));
                start = index;
            }
        }
        ranges.push((start, points.len()));
        ranges
    }

    let all_runs = run_ranges(&points, checked_counts);
    // One output cannot truthfully describe two discontinuous transport runs. If the UI is
    // narrower than the number of runs, retain the newest runs rather than joining or relabelling
    // them; a shorter truthful window is preferable to a fabricated continuous one.
    let first_run = all_runs.len().saturating_sub(max_output);
    // The selected suffix already starts at a verified run boundary.
    // Reuse original indices instead of walking the same runs again.
    let runs = &all_runs[first_run..];

    let mut allocations = vec![1usize; runs.len()];
    let mut remaining = max_output.saturating_sub(runs.len());
    while remaining > 0 {
        let mut best: Option<usize> = None;
        for (index, &(start, end)) in runs.iter().enumerate() {
            let length = end - start;
            if allocations[index] >= length {
                continue;
            }
            best = match best {
                None => Some(index),
                Some(current) => {
                    let current_length = runs[current].1 - runs[current].0;
                    if length * (allocations[current] + 1)
                        > current_length * (allocations[index] + 1)
                    {
                        Some(index)
                    } else {
                        Some(current)
                    }
                }
            };
        }
        let Some(index) = best else {
            break;
        };
        allocations[index] += 1;
        remaining -= 1;
    }

    let mut output = Vec::with_capacity(allocations.iter().sum());
    for (&(run_start, run_end), bucket_count) in runs.iter().zip(allocations) {
        let length = run_end - run_start;
        for bucket in 0..bucket_count {
            let start = run_start + bucket * length / bucket_count;
            let end = run_start + (bucket + 1) * length / bucket_count;
            let mut aggregate = EntryAggregate::new(points[start], mode);
            for point in points[start + 1..end].iter().copied() {
                aggregate.push(point);
            }
            output.push(if checked_counts {
                aggregate.finish_checked(resolution)?
            } else {
                aggregate.finish(resolution)
            });
        }
    }
    Ok(output)
}

#[cfg(test)]
#[path = "meter_history_decimation_count_tests.rs"]
mod count_tests;

#[cfg(test)]
pub(crate) fn decimate_history(
    points: impl Iterator<Item = MeterHistoryEntry>,
    available: usize,
    max_output: usize,
    resolution: MeterHistoryResolution,
) -> Vec<MeterHistoryEntry> {
    decimate_history_mode(points, available, max_output, resolution, MetricMode::Delta)
}
#[cfg(test)]
pub(crate) fn checked_decimate_history(
    points: impl Iterator<Item = MeterHistoryEntry>,
    available: usize,
    max_output: usize,
    resolution: MeterHistoryResolution,
) -> Result<Vec<MeterHistoryEntry>, TimeHistoryCountOverflow> {
    checked_decimate_history_mode(points, available, max_output, resolution, MetricMode::Delta)
}

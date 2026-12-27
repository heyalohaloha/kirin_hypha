// Hypha local extension to MIT-licensed ebur128 0.1.10. See ../HYPHA_FORK.md.
// The gate energies of `Filter::calc_gating_block`, bit for bit, with fewer additions.
// * The 3 s LRA window is the whole buffer, summed in buffer order. A new 100 ms changes only the part
//   from there on, so the running sums kept at every 100 ms boundary before it are still the ones a
//   full summation would reach; the summation continues from the last of them.
// * Channels are independent chains of additions, so two of them run side by side.
use super::{Channel, LRA_WINDOW_100MS};

pub(super) struct GatingSums {
    segment: usize,
    channels: usize,
    /// Raw sums of squares of frames `0..(k + 1) * segment`, at `k * channels + channel`.
    marks: Box<[f64]>,
    /// The first `valid` boundaries still describe the buffer.
    valid: usize,
}

impl GatingSums {
    pub(super) fn new(channels: u32, segment: usize) -> Self {
        let channels = channels as usize;
        Self {
            segment,
            channels,
            marks: vec![0.0; LRA_WINDOW_100MS * channels].into_boxed_slice(),
            valid: 0,
        }
    }

    /// The buffer no longer matches any kept sum.
    pub(super) fn clear(&mut self) {
        self.valid = 0;
    }

    /// Frames from `start` on are about to be rewritten.
    pub(super) fn touched(&mut self, start: usize) {
        self.valid = self.valid.min(start / self.segment);
    }

    /// `calc_gating_block(stride, audio, any index, map)` for a buffer of exactly 3 s; `None` otherwise.
    pub(super) fn whole_buffer(&mut self, audio: &[f64], map: &[Channel]) -> Option<f64> {
        let stride = audio.len() / self.channels;
        if map.len() != self.channels || stride != LRA_WINDOW_100MS * self.segment {
            return None;
        }
        let (segment, channels) = (self.segment, self.channels);
        for k in self.valid..LRA_WINDOW_100MS {
            let (before, now) = self.marks.split_at_mut(k * channels);
            for first in (0..channels).step_by(2) {
                let start = |c: usize| {
                    if k == 0 {
                        0.0
                    } else {
                        before[(k - 1) * channels + c]
                    }
                };
                let data = |c: usize| &audio[c * stride + k * segment..][..segment];
                if first + 1 < channels {
                    let sums = squares_of_two(
                        [start(first), start(first + 1)],
                        data(first),
                        data(first + 1),
                    );
                    now[first..first + 2].copy_from_slice(&sums);
                } else {
                    now[first] = squares(start(first), data(first));
                }
            }
        }
        self.valid = LRA_WINDOW_100MS;
        let last = &self.marks[(LRA_WINDOW_100MS - 1) * self.channels..];
        let mut sum = 0.0;
        for (channel, channel_sum) in map.iter().zip(last) {
            if let Some(weighted) = weighted(channel, *channel_sum) {
                sum += weighted;
            }
        }
        Some(sum / stride as f64)
    }
}

/// `calc_gating_block` with the same arguments.
pub(super) fn block_energy(frames: usize, audio: &[f64], index: usize, map: &[Channel]) -> f64 {
    let stride = audio.len() / map.len();
    let (first_part, second_part) = if index < frames {
        (0..index, stride - frames + index..stride)
    } else {
        (index - frames..index, 0..0)
    };
    let data = |c: usize| &audio[c * stride..(c + 1) * stride];
    let mut sum = 0.0;
    for first in (0..map.len()).step_by(2) {
        let mut sums = [0.0; 2];
        if first + 1 < map.len() {
            for part in [first_part.clone(), second_part.clone()] {
                sums = squares_of_two(sums, &data(first)[part.clone()], &data(first + 1)[part]);
            }
        } else {
            for part in [first_part.clone(), second_part.clone()] {
                sums[0] = squares(sums[0], &data(first)[part]);
            }
        }
        for (channel, channel_sum) in map[first..].iter().zip(sums) {
            if let Some(weighted) = weighted(channel, channel_sum) {
                sum += weighted;
            }
        }
    }
    sum / frames as f64
}

fn weighted(channel: &Channel, channel_sum: f64) -> Option<f64> {
    match channel {
        Channel::Unused => None,
        Channel::LeftSurround
        | Channel::RightSurround
        | Channel::Mp060
        | Channel::Mm060
        | Channel::Mp090
        | Channel::Mm090 => Some(channel_sum * 1.41),
        Channel::DualMono => Some(channel_sum * 2.0),
        _ => Some(channel_sum),
    }
}

fn squares(start: f64, samples: &[f64]) -> f64 {
    samples
        .iter()
        .fold(start, |sum, sample| sum + sample * sample)
}

fn squares_of_two(start: [f64; 2], a: &[f64], b: &[f64]) -> [f64; 2] {
    let [mut sum_a, mut sum_b] = start;
    for (a, b) in a.iter().zip(b) {
        sum_a += a * a;
        sum_b += b * b;
    }
    [sum_a, sum_b]
}

#[cfg(test)]
#[path = "gating_sums_tests.rs"]
mod tests;

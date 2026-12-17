//! Translate a host callback observation into at most two slice-relative edges.
//! This does not transport PCM, publish a Watch field, or own a DAW callback.
use crate::{
    channel_layout::ChannelLayout,
    playback_run_meter::{Change, Edge, FinalizedRun, InputError, PlaybackRunMeter},
};

#[derive(Clone, Copy, Debug)]
pub struct HostBlock {
    pub playing: Option<bool>,
    pub position: Option<i64>,
    pub frames: usize,
    pub sample_rate: u32,
    pub offline: bool,
    /// Active loop bounds in host frames, if explicitly reported, [start,end).
    pub loop_points: Option<(i64, i64)>,
}

pub struct HostEdges {
    entries: [Edge; 2],
    len: usize,
}

impl HostEdges {
    fn new(changes: &[Change]) -> Self {
        let mut entries = [Edge {
            offset: 0,
            change: Change::Stop,
        }; 2];
        for (slot, change) in entries.iter_mut().zip(changes) {
            slot.change = *change;
        }
        Self {
            entries,
            len: changes.len(),
        }
    }

    pub fn as_slice(&self) -> &[Edge] {
        &self.entries[..self.len]
    }
}

#[derive(Clone, Default)]
pub struct HostPlaybackEdges {
    observed: bool,
    armed: bool,
    prior: Option<Prior>,
}

#[derive(Clone)]
struct Prior {
    position: i64,
    expected: i64,
    rate: u32,
}

impl HostPlaybackEdges {
    /// Hosts can signal boundaries only at the block start through this
    /// interface. A loop inside a block cannot be dated from the next block.
    /// A genuine stop is valid even if the host supplies no stopped position.
    pub fn update(&mut self, b: HostBlock) -> HostEdges {
        let first = !self.observed;
        self.observed = true;
        if !b.offline && b.playing == Some(false) {
            self.armed = true;
            return if self.prior.take().is_some() {
                HostEdges::new(&[Change::Stop])
            } else {
                HostEdges::new(&[])
            };
        }
        let next = b.position.and_then(|pos| {
            let n = i64::try_from(b.frames).ok()?;
            Some(Prior {
                position: pos,
                expected: pos.checked_add(n)?,
                rate: b.sample_rate,
            })
        });
        let Some(next) = next.filter(|_| !b.offline && b.playing == Some(true)) else {
            self.armed = false;
            return if self.prior.take().is_some() {
                HostEdges::new(&[Change::Missing, Change::Stop])
            } else {
                HostEdges::new(&[])
            };
        };
        if !self.armed {
            if first {
                // Watch starts on the first playing callback. Preserve that
                // boundary without calling the unobserved prefix complete.
                let rate = next.rate;
                self.prior = Some(next);
                self.armed = true;
                return HostEdges::new(&[Change::Start(rate), Change::Missing]);
            }
            return HostEdges::new(&[]);
        }
        let change = match self.prior.as_ref() {
            None => Some(Change::Start(next.rate)),
            Some(prev) if prev.rate != next.rate => Some(Change::Rate(next.rate)),
            Some(prev) if prev.expected != next.position => {
                let wrap = b.loop_points.is_some_and(|(start, end)| {
                    start < end
                        && (start..end).contains(&prev.position)
                        && prev.expected == end
                        && next.position == start
                });
                Some(if wrap { Change::Loop } else { Change::Seek })
            }
            Some(_) => None,
        };
        self.prior = Some(next);
        HostEdges::new(change.as_slice())
    }
}

/// Measurement-side adapter. The caller supplies complete accepted PCM blocks
/// in producer order, after verifying their transport receipt. A dropped
/// receipt must not be replaced with an inferred transport state.
pub struct HostPlaybackMeter {
    edges: HostPlaybackEdges,
    meter: PlaybackRunMeter,
    channels: usize,
}

impl HostPlaybackMeter {
    pub fn new(source: u64, epoch: u64, layout: ChannelLayout) -> Self {
        Self {
            edges: HostPlaybackEdges::default(),
            meter: PlaybackRunMeter::new(source, epoch, layout),
            channels: layout.channel_count(),
        }
    }

    pub(crate) fn invalidate_at(
        &mut self,
        first_input_frame: u64,
        emit: impl FnMut(FinalizedRun),
    ) -> Result<(), InputError> {
        self.meter.consume(
            first_input_frame,
            &[],
            &[
                Edge {
                    offset: 0,
                    change: Change::Missing,
                },
                Edge {
                    offset: 0,
                    change: Change::Stop,
                },
            ],
            emit,
        )?;
        self.edges = HostPlaybackEdges {
            observed: true,
            ..HostPlaybackEdges::default()
        };
        Ok(())
    }

    pub fn consume(
        &mut self,
        first_input_frame: u64,
        pcm: &[f64],
        block: HostBlock,
        emit: impl FnMut(FinalizedRun),
    ) -> Result<(), InputError> {
        let expected_samples = block
            .frames
            .checked_mul(self.channels)
            .ok_or(InputError::Overflow)?;
        if pcm.len() != expected_samples {
            return Err(InputError::Misaligned);
        }
        // A malformed/replayed block must not advance the host classifier.
        let mut next = self.edges.clone();
        let edges = next.update(block);
        self.meter
            .consume(first_input_frame, pcm, edges.as_slice(), emit)?;
        self.edges = next;
        Ok(())
    }
}

#[cfg(test)]
#[path = "playback_run_host_tests.rs"]
mod host_contract;

//! Non-RT AUTO refinement, in coordinates of one already-qualified gain plan.
use crate::{
    measure_presentation::repeats::subtraction_roundoff, measure_result_owner::MeasureTicket,
};
use std::{collections::BTreeSet, num::NonZeroU64};

const COARSE_OCTAVE_POINTS: usize = 31;
const COARSE_LEVEL_POINTS: usize = 11;
const NEIGHBOR_CHANGE_DB: f64 = 0.5;
const REPEAT_SPREAD_DB: f64 = 0.1;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct GridGainTake {
    pub receipt: NonZeroU64,
    pub gain_db: f64,
}

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd)]
pub struct RefinementPoint {
    /// Index on the same frequency origin as the coarse plan, at 1/6 octave.
    pub sixth_octave: u8,
    /// Sampled input level, in centi-dBFS. The fine increment is 150.
    pub input_cdbfs: i16,
}

/// Observed value for the AUTO terrain. The owner's resolved plan supplies
/// the frequency labels; an index cannot stand in for measured Hz.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct AutoGainCell {
    pub third_octave_index: u8,
    pub input_cdbfs: i16,
    pub median_gain_db: f64,
    pub repeat_spread_db: f64,
}

#[derive(Clone, Copy)]
struct GainSummary {
    median: f64,
    spread: f64,
    unsettled: bool,
}

#[derive(Clone)]
pub struct AutoGainGrid {
    ticket: MeasureTicket,
    coarse: [[Option<GainSummary>; COARSE_LEVEL_POINTS]; COARSE_OCTAVE_POINTS],
    accepted_receipts: BTreeSet<NonZeroU64>,
}

impl AutoGainGrid {
    pub fn new(ticket: MeasureTicket) -> Self {
        Self {
            ticket,
            coarse: [[None; COARSE_LEVEL_POINTS]; COARSE_OCTAVE_POINTS],
            accepted_receipts: BTreeSet::new(),
        }
    }

    /// The owner attaches the capture evidence for this exact cell/recipe.
    /// An index or display state alone does not authorize a capture.
    pub fn observe(
        &mut self,
        ticket: MeasureTicket,
        third_octave: usize,
        level_step: usize,
        takes: [GridGainTake; 3],
    ) -> bool {
        if ticket != self.ticket
            || takes
                .iter()
                .any(|t| !t.gain_db.is_finite() || self.accepted_receipts.contains(&t.receipt))
            || takes[0].receipt == takes[1].receipt
            || takes[0].receipt == takes[2].receipt
            || takes[1].receipt == takes[2].receipt
        {
            return false;
        }
        let Some(cell) = self
            .coarse
            .get_mut(third_octave)
            .and_then(|row| row.get_mut(level_step))
        else {
            return false;
        };
        if cell.is_some() {
            return false; // An earlier observation of this exact run is not overwritten.
        }
        let mut levels = takes.map(|take| take.gain_db);
        levels.sort_by(f64::total_cmp);
        let spread = levels[2] - levels[0];
        if !spread.is_finite() {
            return false;
        }
        *cell = Some(GainSummary {
            median: levels[1],
            spread,
            unsettled: spread
                > REPEAT_SPREAD_DB + subtraction_roundoff(levels[2], levels[0], REPEAT_SPREAD_DB),
        });
        // A capture of one recipe cell is not evidence of another. Consume
        // receipts only after all checks so a failed observation can retry.
        self.accepted_receipts
            .extend(takes.map(|take| take.receipt));
        true
    }

    /// Present only positively observed cells of this ticket. The phase,
    /// capture owner and current waveform are not altered by this read.
    pub fn measured_terrain(&self, ticket: MeasureTicket) -> Option<Vec<AutoGainCell>> {
        if ticket != self.ticket {
            return None;
        }
        Some(
            self.coarse
                .iter()
                .enumerate()
                .flat_map(|(third_octave, row)| {
                    row.iter().enumerate().filter_map(move |(level, cell)| {
                        let cell = cell.as_ref()?;
                        Some(AutoGainCell {
                            third_octave_index: third_octave as u8,
                            input_cdbfs: -6_000 + 600 * level as i16,
                            median_gain_db: cell.median,
                            repeat_spread_db: cell.spread,
                        })
                    })
                })
                .collect(),
        )
    }

    pub(crate) fn observed_cells(&self, ticket: MeasureTicket) -> Option<usize> {
        if ticket != self.ticket {
            return None;
        }
        Some(
            self.coarse
                .iter()
                .flatten()
                .filter(|cell| cell.is_some())
                .count(),
        )
    }

    /// Refine only fully observed coarse tiles. Type and shape of the result
    /// do not imply the worker may emit a signal or that a plan passed U07.
    pub fn refinement_points(&self, ticket: MeasureTicket) -> Option<Vec<RefinementPoint>> {
        if ticket != self.ticket {
            return None;
        }
        let mut out = BTreeSet::new();
        for x in 0..COARSE_OCTAVE_POINTS - 1 {
            for y in 0..COARSE_LEVEL_POINTS - 1 {
                let [Some(a), Some(b), Some(c), Some(d)] = [
                    self.coarse[x][y],
                    self.coarse[x + 1][y],
                    self.coarse[x][y + 1],
                    self.coarse[x + 1][y + 1],
                ] else {
                    continue;
                };
                let unsettled = [a, b, c, d].iter().any(|cell| cell.unsettled);
                let steep = [(a, b), (a, c), (b, d), (c, d)]
                    .iter()
                    .any(|(left, right)| {
                        let delta = (left.median - right.median).abs();
                        delta.is_finite()
                            && delta
                                > NEIGHBOR_CHANGE_DB
                                    + subtraction_roundoff(
                                        left.median,
                                        right.median,
                                        NEIGHBOR_CHANGE_DB,
                                    )
                    });
                if !unsettled && !steep {
                    continue;
                }
                for xf in 2 * x..=2 * x + 2 {
                    for yf in 4 * y..=4 * y + 4 {
                        if xf % 2 == 0 && yf % 4 == 0 {
                            continue; // Coarse corners are already observed.
                        }
                        out.insert(RefinementPoint {
                            sixth_octave: xf as u8,
                            input_cdbfs: -6_000 + 150 * yf as i16,
                        });
                    }
                }
            }
        }
        Some(out.into_iter().collect())
    }
}

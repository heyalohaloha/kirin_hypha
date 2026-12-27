//! What a continued list must measure again, so that no value and no drawn line
//! mixes two settings of the chain: a cut group is taken again from its head.
use super::{refinement, Advance, AutoSession, Cell, Family};
use crate::measure_auto_grid::AutoGainGrid;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Group {
    /// Every level of LEVEL x FREQ: each drawn line crosses all frequencies.
    Gain,
    /// The static curve, and the times that take their compressor name from it.
    Static,
    /// The silent floor and the THD+N that is judged against it.
    Quiet,
}

const NOT_ADDED: &str = "Not added after a resume: the earlier points are from another trial";

fn group(cell: Cell) -> Option<Group> {
    match cell {
        Cell::Gain(..) | Cell::HistoryGain(..) => Some(Group::Gain),
        Cell::Static(_) | Cell::HistoryStatic(_) | Cell::Single(Family::AttackRelease) => {
            Some(Group::Static)
        }
        Cell::Single(Family::NoiseFloor | Family::Thdn) => Some(Group::Quiet),
        Cell::Single(_) => None,
    }
}

impl AutoSession {
    fn head(&self, g: Group) -> Option<usize> {
        self.queue.iter().position(|&c| group(c) == Some(g))
    }

    /// Goes back to the head of the earliest group the stop cut. The ledger is
    /// one sequence, so whatever followed that head is measured again as well.
    /// Returns the ordinal measured next.
    pub fn resume_groups(&mut self) -> u32 {
        let next = self.cursor;
        let cut = |g: &Group| {
            let is = |c: &Cell| group(*c) == Some(*g);
            self.queue[..next].iter().any(is) && self.queue[next..].iter().any(is)
        };
        let mut from = [Group::Gain, Group::Static, Group::Quiet]
            .into_iter()
            .filter(cut)
            .filter_map(|g| self.head(g))
            .min()
            .unwrap_or(next);
        let fixed = refinement::initial(self.plan, self.context.calibration.is_some()).len();
        // Added points follow the whole list; dropping them drops gain points too.
        if from < next && from < fixed && self.queue.len() > fixed {
            from = from.min(self.head(Group::Gain).unwrap_or(from));
        }
        if from < next {
            self.rewind(from, fixed);
        }
        self.trial_floor = from + 1;
        (from + 1) as u32
    }

    fn rewind(&mut self, index: usize, fixed: usize) {
        let ordinal = (index + 1) as u32;
        self.completed.retain(|&k, _| k < ordinal);
        self.unavailable.retain(|&k, _| k < ordinal);
        if index < fixed && self.queue.len() > fixed {
            self.queue.truncate(fixed);
            self.refined = false;
        }
        if self.head(Group::Gain).is_some_and(|head| index <= head) {
            self.grid = AutoGainGrid::new(self.context.ticket);
        }
        self.cursor = index;
        self.inflight = None;
        self.state = Advance::More;
    }

    /// A point added between older points would join two settings in one line,
    /// so only a group measured entirely in this trial gets added points.
    fn in_this_trial(&self, cell: Cell) -> bool {
        group(cell)
            .and_then(|g| self.head(g))
            .is_none_or(|head| head + 1 >= self.trial_floor)
    }

    /// Added points this list cannot measure are accounted for, with why.
    pub(super) fn skip_unmixable(&mut self) {
        let fixed = refinement::initial(self.plan, self.context.calibration.is_some()).len();
        while self.cursor >= fixed
            && self
                .queue
                .get(self.cursor)
                .is_some_and(|&c| !self.in_this_trial(c))
        {
            let ordinal = (self.cursor + 1) as u32;
            self.unavailable.insert(ordinal, NOT_ADDED.into());
            self.cursor += 1;
        }
    }

    /// Whether an item of this kind stays measured (or accounted as missing).
    pub fn keeps(&self, is: impl Fn(Cell) -> bool) -> bool {
        self.queue[..self.cursor].iter().any(|&c| is(c))
    }

    pub fn missing_items(&self) -> impl Iterator<Item = (Cell, &str)> {
        self.unavailable
            .iter()
            .filter_map(|(&k, why)| Some((*self.queue.get(k as usize - 1)?, why.as_str())))
    }

    pub fn list(&self) -> super::AutoPlan {
        self.plan
    }
}

#[cfg(test)]
#[path = "measure_auto_resume_groups_tests.rs"]
mod tests;

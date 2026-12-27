//! A list continued in more than one trial keeps each item's real run number.
//! The journal keeps the list's own run; only the serialized copy says who measured what.
use super::{Id, Journal, Observation, Part, Receipt, RunContext, Snapshot, State};
use serde::Serialize;
use std::collections::{BTreeMap, BTreeSet};

/// An earlier trial whose items are in this file.
#[derive(Clone, Copy, Debug, PartialEq, Serialize)]
pub struct ResumedRun {
    pub run: Id,
    pub pair_epoch: Id,
}

pub(super) struct Relabelled {
    context: RunContext,
    completed: BTreeMap<u32, Observation>,
    pub(super) reports: BTreeMap<u32, Receipt>,
}

impl Relabelled {
    pub(super) fn over<'s>(&'s self, base: Snapshot<'s>) -> Snapshot<'s> {
        Snapshot {
            context: &self.context,
            completed: &self.completed,
            ..base
        }
    }
}

impl Part {
    /// The run of the trial that measured this part's items.
    pub fn in_trial(mut self, run: u64) -> Self {
        self.trial_run = run;
        self
    }
}

impl super::Cursor {
    /// The list went back: rows from `first` on are collected again.
    pub fn rewind(&mut self, first: usize) {
        self.through = self.through.min(first);
    }
}

impl Journal {
    /// Inspect the candidate prefix without deleting anything on failure.
    pub(super) fn proposed_prefix<'a>(
        &'a self,
        p: &'a Part,
    ) -> (bool, usize, usize, usize, &'a RunContext) {
        let rewinding = p.first < self.completed.len() + self.unavailable.len()
            && (p.context.run, p.context.pair_epoch) == (self.context.run, self.context.pair_epoch);
        if rewinding {
            (
                true,
                self.completed
                    .keys()
                    .filter(|&&k| k as usize <= p.first)
                    .count(),
                self.unavailable
                    .keys()
                    .filter(|&&k| k as usize <= p.first)
                    .count(),
                self.plan.len().min(p.planned),
                if p.first == 0 {
                    &p.context
                } else {
                    &self.context
                },
            )
        } else {
            (
                false,
                self.completed.len(),
                self.unavailable.len(),
                self.plan.len(),
                &self.context,
            )
        }
    }
    /// A continued list that goes back drops what it measures again. Back to
    /// the very start, the file takes the new trial's description too.
    pub(super) fn rewind(&mut self, p: &Part) {
        let c = &p.context;
        if p.first >= self.completed.len() + self.unavailable.len()
            || (c.run, c.pair_epoch) != (self.context.run, self.context.pair_epoch)
        {
            return;
        }
        let kept = |k: &u32| *k as usize <= p.first;
        self.completed.retain(|k, _| kept(k));
        self.unavailable.retain(|k, _| kept(k));
        self.reports.retain(|k, _| kept(k));
        self.measured_in.retain(|k, _| kept(k));
        self.derived.retain(|c| kept(&c.ordinal));
        self.plan.truncate(p.planned);
        self.finished = false;
        if p.first == 0 {
            self.context = c.clone();
        }
    }

    pub(super) fn note_trial(&mut self, run: u64, passed: usize, accounted: usize) {
        if let Some(run) = Id::new(run).filter(|run| *run != self.context.run) {
            for ordinal in passed + 1..=accounted {
                self.measured_in.insert(ordinal as u32, run);
            }
        }
    }

    /// None for a list measured in one trial: the file is written as before.
    pub(super) fn relabelled(&self) -> Option<Relabelled> {
        if self.measured_in.is_empty() {
            return None;
        }
        let run_of = |k: u32| *self.measured_in.get(&k).unwrap_or(&self.context.run);
        let items: BTreeSet<u32> = self
            .completed
            .keys()
            .chain(self.reports.keys())
            .copied()
            .collect();
        let current = run_of(*items.last()?);
        let mut context = self.context.clone();
        context.run = current;
        for run in items.iter().map(|&k| run_of(k)) {
            let earlier = ResumedRun {
                run,
                pair_epoch: context.pair_epoch,
            };
            if run != current && !context.resumed_runs.contains(&earlier) {
                context.resumed_runs.push(earlier);
            }
        }
        let mut completed = self.completed.clone();
        for edge in completed.values_mut().flat_map(|o| &mut o.evidence) {
            // CPU cites the pink capture, so it keeps the run that measured pink.
            edge.point.run = run_of(edge.point.ordinal);
        }
        let mut reports = self.reports.clone();
        for (k, report) in &mut reports {
            report.session = run_of(*k).get();
        }
        Some(Relabelled {
            context,
            completed,
            reports,
        })
    }
}

pub(super) fn word(s: State) -> &'static str {
    match s {
        State::Measured => "measured",
        State::Varying => "varying",
        State::History => "history",
        State::LowCoherence => "low_coherence",
        State::BelowFloor => "below_floor",
        State::OutOfRange => "out_of_range",
        State::Uncalibrated => "uncalibrated",
        State::DelayUnstable => "delay_unstable",
        State::NotMeasured => "not_measured",
        State::Changed => "changed",
    }
}
pub(super) fn number(v: Option<f64>) -> String {
    v.map(|x| x.to_string()).unwrap_or_default()
}

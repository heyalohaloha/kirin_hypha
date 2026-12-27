//! A stopped or interrupted AUTO keeps its ledger in this POST process, so the
//! user can continue with the items not yet measured. Nothing here authorizes
//! output: the continued trial takes a fresh press and passes every safety
//! level again from -60 dBFS.
use super::{controls, Journey, Prepared, ProductCapture};
use kirin_measure::{
    measure_auto_inventory::session::{AutoPlan, Cell as Item, Family},
    measure_result_owner::MeasureResultOwner,
    measure_result_owner::MeasureTicket,
};
use std::{cell::Cell, sync::Arc, sync::Mutex};

/// One per POST instance; the oldest leaves first.
const KEPT: usize = 8;
static PARKED: Mutex<Vec<Box<Journey>>> = Mutex::new(Vec::new());
thread_local!(static WANTED: Cell<bool> = const { Cell::new(false) });
thread_local!(static LIST: Cell<Option<AutoPlan>> = const { Cell::new(None) });

/// Set for the one prepare call that the request marked as a continuation.
pub(in super::super) struct Wanted;
impl Wanted {
    pub(in super::super) fn arm(yes: bool) -> Self {
        WANTED.set(yes);
        LIST.set(None);
        Self
    }
    /// The list chosen now: a parked Quick is never continued as Full.
    pub(in super::super) fn list(self, plan: AutoPlan) -> Self {
        LIST.set(Some(plan));
        self
    }
}
impl Drop for Wanted {
    fn drop(&mut self) {
        WANTED.set(false);
        LIST.set(None);
    }
}

fn same_post(a: &Prepared, b: &Prepared) -> bool {
    a.pair.post.project == b.pair.post.project && a.pair.post.instance == b.pair.post.instance
}

impl Journey {
    /// The same pair, route, device buffer and plan. Preparation and clock numbers are
    /// expected to differ; the new trial proves them again itself.
    fn fits(&self, spec: &Prepared, limit: i16) -> bool {
        let side = |a: &super::super::Endpoint, b: &super::super::Endpoint| {
            let (x, y) = (&a.host, &b.host);
            // A confirmed device gets a new number each time it is chosen.
            x.device_identity == y.device_identity
                && a.route == b.route // topology moves on any project edit (REAPER)
                && a.wired == b.wired // the one way out of PRE's sound, as read then
                && x.os == y.os
                && x.arch == y.arch
                && x.executable == y.executable
                && x.version == y.version
                && (x.rate, x.buffer, x.channels, x.precision)
                    == (y.rate, y.buffer, y.channels, y.precision)
                && (x.wrapper, x.clock_source) == (y.wrapper, y.clock_source)
                && a.build == b.build
                && a.project == b.project
                && a.instance == b.instance
                && a.process == b.process
        };
        let (a, b) = (&self.first.pair, &spec.pair);
        side(&a.pre, &b.pre)
            && side(&a.post, &b.post)
            && a.generation == b.generation
            && a.plan == b.plan
            && self.ceiling == f64::from(limit) / 100.
    }
}

/// Called once for a new first trial. Without a continuation request the trial
/// keeps the owner it just made; with one it takes the parked ledger and its
/// owner, or is refused (never a silent restart of the whole list).
pub(in super::super) fn adopt(
    spec: &Prepared,
    limit: i16,
    journey: &mut Option<Box<Journey>>,
    made: (Arc<MeasureResultOwner>, MeasureTicket),
) -> Option<(Arc<MeasureResultOwner>, MeasureTicket)> {
    if journey.is_some() || !WANTED.get() {
        return Some(made);
    }
    let parked = PARKED.lock().ok()?;
    let kept = parked.iter().find(|j| same_post(&j.first, spec))?;
    // The file can name at most 256 earlier runs.
    let other_list = LIST.get().is_some_and(|plan| plan != kept.session.list());
    if other_list || !kept.fits(spec, limit) || kept.resumes >= 256 {
        return None;
    }
    let mut copy = kept.clone();
    drop(parked);
    copy.parked = false;
    copy.first = *spec;
    copy.trial_run = spec.pair.run;
    copy.resumes += 1;
    // The list keeps its own run number; the interrupted item is counted again.
    copy.first.pair.run = copy.session.run_id().get();
    copy.pending = None;
    copy.session.resume();
    copy.regroup()?;
    copy.resumed_from = copy.session.passed();
    copy.check_reference = true;
    copy.restarted = false;
    let made = (Arc::clone(&copy.keep), copy.owner);
    *journey = Some(copy);
    Some(made)
}

/// A change of PRE to POST gain above this is another setup.
const SAME_GAIN_DB: f64 = 0.1;

impl Journey {
    /// Drops what a cut group must measure again, here and in the counts.
    fn regroup(&mut self) -> Option<()> {
        let next = self.session.resume_groups();
        self.cursor = next - 1;
        self.file_cursor.rewind(self.cursor as usize);
        let absent = controls::Absent::ALL.map(controls::Absent::reason);
        (self.missing, self.unfound, self.gaps) = (0, 0, 0);
        for (cell, why) in self.session.missing_items() {
            self.missing += 1;
            self.unfound += u32::from(absent.contains(&why));
            self.gaps |= controls::reason(cell);
        }
        let single = |f| move |c| c == Item::Single(f);
        if !(self.session).keeps(|c| matches!(c, Item::Static(_))) {
            self.compressor = Default::default();
        }
        if !self.session.keeps(single(Family::NoiseFloor)) {
            self.noise = None;
        }
        // CPU is read while Pink plays, so a finished Pink keeps its one trial's
        // reading; a cut Pink is measured again and read again.
        if !self.session.keeps(single(Family::Pink)) {
            self.timing = Default::default();
        }
        if !self.session.keeps(single(Family::Sync)) {
            self.delay = None;
        }
        Some(())
    }
    /// The first safety level of a continued trial is the reference: the same
    /// 1 kHz step the list began with. Another gain starts the list over.
    pub(in super::super) fn referenced(
        mut self: Box<Self>,
        p: &ProductCapture,
        gain: f32,
    ) -> Option<Box<Self>> {
        if !self.check_reference || p.binding.trial().ordinal != 1 {
            return Some(self);
        }
        self.check_reference = false;
        let list = self.session.run_id();
        if (super::reference_of(p)? - self.reference).abs() <= SAME_GAIN_DB {
            return Some(self);
        }
        let mut fresh = Self::begin_list(p, gain, list)?;
        (fresh.trial_run, fresh.resumes) = (p.spec.pair.run, self.resumes);
        fresh.restarted = true;
        self.parked = true; // the old list must not return
        Some(fresh)
    }
}

// However a trial ends, the ledger passes through here once it is let go.
impl Drop for Journey {
    fn drop(&mut self) {
        // A continuation that counted nothing new (an offer dropped before the
        // press, or a stop during the safety levels) leaves the kept list alone:
        // it went back to the head of a cut group and holds fewer items.
        let nothing_new = self.resumed_from > 0 && self.session.passed() <= self.resumed_from;
        if self.parked || nothing_new {
            return;
        }
        let Ok(mut parked) = PARKED.lock() else {
            return;
        };
        if !self.session.can_resume() {
            let run = self.session.run_id();
            parked.retain(|j| j.session.run_id() != run);
            return;
        }
        parked.retain(|j| !same_post(&j.first, &self.first));
        if parked.len() >= KEPT {
            parked.remove(0);
        }
        let mut copy = Box::new(self.clone());
        copy.parked = true;
        parked.push(copy);
    }
}

/// Items already passed by the parked list of this AUTO run, or zero.
#[no_mangle]
pub extern "C" fn kirin_hypha_auto_parked(run: u64) -> u32 {
    std::panic::catch_unwind(|| {
        PARKED.lock().map_or(0, |parked| {
            parked
                .iter()
                .find(|j| j.session.run_id().get() == run)
                .map_or(0, |j| u32::try_from(j.session.passed()).unwrap_or(0))
        })
    })
    .unwrap_or(0)
}

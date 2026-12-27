//! One non-RT AUTO ledger per user action. This never authorizes a probe:
//! the exact same route, observation, clock and bounded permit checks still
//! apply at each transition through the native safety and emission controls.
//! Starting and reading back one AUTO journey. The first exact capture fixes
//! the route, ceiling and owner; later captures only match against them.
use super::*;

#[path = "measure_auto_compressor_connect.rs"]
mod compressor;
pub(crate) use compressor::Compressor;

pub(super) fn reference_of(p: &ProductCapture) -> Option<f64> {
    let capture = p.capture.as_ref()?;
    super::super::reference_gain_db(
        &p.table,
        capture.sample_rate_hz(),
        capture.samples()?,
        capture.channels(),
    )
}
impl Journey {
    pub(in super::super) fn begin(p: &ProductCapture, gain: f32) -> Option<Box<Self>> {
        Self::begin_list(p, gain, Id::new(p.spec.pair.run)?)
    }
    /// A continued list that starts over keeps its own number `list`.
    pub(super) fn begin_list(p: &ProductCapture, gain: f32, list: Id) -> Option<Box<Self>> {
        let h = &p.spec.pair.pre.host;
        let owner = p.binding.ticket();
        let id = Id::new(p.spec.pair.run)?;
        let trial = p.binding.trial();
        if p.automatic != 1
            || trial.ordinal != 1
            || trial.peak_cdbfs != -6000
            || !gain.is_finite()
            || gain >= 20.
        {
            return None;
        }
        let context = RunContext {
            ticket: owner,
            run: list,
            pair_epoch: Id::new(p.spec.pair.generation)?,
            project_hash: super::super::measure_pair_storage_project(&p.spec.pair)?.to_owned(),
            pre_instance_id: read(&p.spec.pair.pre.instance)?.to_owned(),
            post_instance_id: read(&p.spec.pair.post.instance)?.to_owned(),
            os: read(&h.os)?.to_owned(),
            daw_version: read(&h.version)?.to_owned(),
            host: read(&h.executable)?.to_owned(),
            hypha_version: read(&p.spec.pair.pre.build)?.rsplit_once(':')?.1.to_owned(),
            wrapper: match h.wrapper {
                1 => Wrapper::Au,
                2 => Wrapper::Vst3,
                3 => Wrapper::Aax,
                _ => return None,
            },
            sample_rate: h.rate,
            buffer_frames: h.buffer,
            block_frames: (h.frames != h.buffer).then_some(h.frames),
            calibration: None,
            delay_samples: p.observed_delay?,
            resumed_runs: Vec::new(),
        };
        let mut session = session::begin_auto(context, p.phase.auto_plan)?;
        let ceiling = f64::from(p.limit) / 100.;
        let cell = session.next_cell()?;
        let res = resolve_cell(cell, h.rate, Id::new(p.spec.pair.plan)?, id.get(), ceiling).ok()?;
        let (start, end) = p.phase.span.as_ref()?.range();
        if cell != Cell::Single(Family::Safety)
            || res.recipe.program_digest != p.table.program_digest()
            || (end.checked_sub(start.position)? as u64) != res.recipe.frames.get()
            || start.clock_id != p.spec.pair.clock
            || start.epoch != p.spec.preparation
        {
            return None;
        }
        let ticket = session.next_recipe(res.recipe)?;
        let receipt = Id::new(p.spec.pair.take)?;
        let proof = evidence(
            &ticket,
            receipt,
            p.table.program_digest(),
            start,
            start.position,
            ticket.recipe.frames,
        )?;
        if session.accept(session::ObservedMetrics {
            ticket,
            owner,
            qualified: true,
            takes: vec![GridGainTake {
                receipt,
                gain_db: f64::from(gain),
            }],
            evidence: vec![proof],
        }) != Advance::More
        {
            return None;
        }
        let mut first = p.spec;
        first.pair.run = list.get();
        Some(Box::new(Self {
            session,
            owner,
            first,
            file_cursor: Default::default(),
            pending: None,
            ceiling,
            baseline: p.observed_delay?,
            delay: None,
            forecast_repeat: None,
            cursor: 1,
            missing: 0,
            unfound: 0,
            gaps: 0,
            timing: Default::default(),
            noise: None,
            compressor: Compressor::default(),
            keep: Arc::clone(&p._owner),
            parked: false,
            trial_run: id.get(),
            resumes: 0,
            resumed_from: 0,
            check_reference: false,
            restarted: false,
            pending_dense: None,
            ready_dense: None,
            ready_added: None,
            reference: super::reference_of(p)?,
        }))
    }
    pub(in super::super) fn matches(&self, p: &ProductCapture) -> bool {
        let mut fixed = self.first;
        fixed.pair.run = p.spec.pair.run;
        fixed.pair.take = p.spec.pair.take;
        fixed == p.spec
            && p.observed_delay.is_some_and(|d| {
                (self.delay.unwrap_or(self.baseline) - d).abs()
                    <= same_path_samples(p.table.rate_hz())
            })
            && self.owner == p.binding.ticket()
            && p.automatic == 1
            && self.ceiling == f64::from(p.limit) / 100.
    }
    pub(in super::super) fn accepted_rows(&mut self) -> Option<session::bundle::file::Part> {
        self.file_cursor.collect(&self.session)
    }
    pub(in super::super) fn progress(
        &mut self,
        out: &mut ResultPoint,
        observed_repeat: Option<f64>,
    ) -> Option<()> {
        if let Some(seconds) = observed_repeat.filter(|x| x.is_finite()) {
            self.forecast_repeat =
                Some(self.forecast_repeat.map_or(seconds, |old| old.max(seconds)));
        }
        let (done, total) = self.session.counts();
        out.measured = done.try_into().ok()?;
        out.total = total.try_into().ok()?;
        out.missing = self.missing;
        out.unfound = self.unfound;
        let remaining = self
            .session
            .remaining_seconds_with_observed_return(self.forecast_repeat)
            * 1000.0;
        out.remaining_ms = if self.forecast_repeat.is_some() {
            remaining.ceil() as u32
        } else {
            remaining as u32
        };
        out.gaps = self.gaps
            | self.timing_flags(out.ordinal)
            | u32::from(self.session.hardware_status().is_some());
        out.gaps |= u32::from(self.restarted) << 31;
        out.finished = u32::from(self.session.state() == Advance::Complete);
        Some(())
    }
}

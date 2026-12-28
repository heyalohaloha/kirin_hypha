//! Non-RT immutable program resolution. This never issues a permit.
use super::*;
/// Why a recipe was not prepared, and whether that is because nothing was there.
type Refusal = (Option<controls::Absent>, &'static str);

impl Journey {
    pub(super) fn resolve(
        &self,
        cell: Cell,
    ) -> Result<(FixedProgram, session::ResolvedRecipe), Refusal> {
        let rate = self.first.pair.pre.host.rate;
        let plan = Id::new(self.first.pair.plan).ok_or((None, "Unknown plan"))?;
        let seed = self.first.pair.run;
        let (mut q, recipe) = Self::compile(
            &self.first,
            self.ceiling,
            seed,
            plan,
            rate,
            cell,
            self.delay.is_some(),
            false,
        )
        .map_err(|why| (None, why))?;
        if cell == Cell::Single(Family::Thdn) {
            let absent = controls::Absent::SilentReturn;
            let (control, ordinal, _) = self.noise.ok_or((Some(absent), absent.reason()))?;
            if ordinal.checked_add(1) != Some(self.cursor) {
                return Err((None, "Stale quiet reference"));
            }
            q.controls.harmonic_floor = Some(control);
        }
        Ok((q, recipe))
    }
    #[allow(clippy::too_many_arguments)]
    pub(in super::super) fn compile(
        spec: &Prepared,
        ceiling: f64,
        seed: u64,
        plan: Id,
        rate: u32,
        cell: Cell,
        aligned: bool,
        legacy_static: bool,
    ) -> Result<(FixedProgram, session::ResolvedRecipe), &'static str> {
        use self::Cell::*;
        use self::Family::*;
        use kirin_measure::engine::{metric_rate_supported, RateMetric};
        if (cell == Single(Smpte) && !metric_rate_supported(rate, RateMetric::Carrier(7120)))
            || (cell == Single(TwinTone)
                && !metric_rate_supported(rate, RateMetric::Carrier(21000)))
        {
            return Err("Not measured at this sample rate");
        }
        use kirin_measure::measure_purpose_plan::imd::ImdDesignRecipe;
        use kirin_measure::measure_purpose_plan::stereo::StereoStimulusAxis as Axis;
        // No channel controls, bypass runs, independent noise floors or
        // calibration may be inferred from the ordinal or a UI preset.
        let kind = match cell {
            Single(Sync) => MetricPlan::Sync,
            Single(f @ (LowHarmonics | LowModulation | LowStep)) => MetricPlan::LowTake(f),
            Single(Step) => MetricPlan::TimeStep,
            Single(Burst) => MetricPlan::TimeBurst,
            Single(AttackRelease) => MetricPlan::AttackRelease,
            Single(Loudness) if spec.pair.pre.host.channels != 2 => {
                return Err("Requires the calibrated stereo level probe");
            }
            Single(Pink) => MetricPlan::Pink,
            Single(Loudness) => MetricPlan::Level,
            Single(TruePeak | TruePeakPair) => MetricPlan::Peak,
            Gain(..) | Static(..) | HistoryStatic(..) | HistoryGain(..) => MetricPlan::Level,
            Single(Sweep) => MetricPlan::Sweep,
            Single(HarmonicSweep) => MetricPlan::LogOrders,
            Single(NoiseFloor) => MetricPlan::SilentReturn,
            Single(Left | Right | Mid | Side) if spec.pair.pre.host.channels != 2 => {
                return Err("Requires a matched stereo route");
            }
            Single(Left) => MetricPlan::Column(Axis::Left),
            Single(Right) => MetricPlan::Column(Axis::Right),
            Single(Mid) => MetricPlan::Column(Axis::Mid),
            Single(Side) => MetricPlan::Column(Axis::Side),
            Single(Harmonics18 | Harmonics6) => MetricPlan::ToneGroup(false),
            Single(Thdn) => MetricPlan::ToneGroup(true),
            Single(Smpte) => MetricPlan::Level, // resolved below with the signed recipe peak
            Single(TwinTone) => MetricPlan::Level, // resolved below with the signed recipe peak
            Single(Alias) => MetricPlan::Level, // replaced by exact sealed peak below
            Single(Cpu) => return Err("CPU STATE UNKNOWN"),
            Single(Hardware) => return Err("HARDWARE UNCALIBRATED"),
            Single(Safety) => return Err("Safety is owned by the stage permit"),
        };
        if !aligned && !matches!(kind, MetricPlan::Sync) {
            return Err("No measured clock alignment");
        }
        use kirin_measure::measure_probe_signal::{
            program::{resolve_cell_for_layout, resolve_legacy_static_for_layout},
            ProbeError,
        };
        let mono = spec.pair.pre.host.channels == 1;
        let raw = match (legacy_static, cell) {
            (true, Static(level)) => {
                resolve_legacy_static_for_layout(level, rate, plan, seed, ceiling, mono)
            }
            (true, _) => return Err("Not a legacy static point"),
            (false, _) => resolve_cell_for_layout(cell, rate, plan, seed, ceiling, mono),
        }
        .map_err(|error| match (cell, error) {
            (Gain(..) | HistoryGain(..), ProbeError::InvalidFrequency) => {
                "Frequency is outside the measurement band at this sample rate"
            }
            _ => "Rate, level or source unavailable",
        })?;
        let ResolvedCell {
            recipe,
            program,
            pink,
        } = if cell == Single(Sync) {
            raw
        } else {
            raw.with_sync(rate, ceiling)
                .map_err(|_| "Could not synchronize stimulus")?
        };
        let metric = if let Gain(..) | Static(..) = cell {
            let seconds = if legacy_static {
                1
            } else {
                cell.ordinary_level_dwell_seconds()
            };
            if recipe.frames.get() != u64::from(seconds) * u64::from(rate)
                || recipe.actual_hz.fract() != 0.
                || recipe.actual_hz < 1.
            {
                return Err("Not a coherent level point");
            }
            let key = GridKey {
                bin: recipe.actual_hz as usize,
                input_mdbfs: i32::from(recipe.level_cdbfs) * 10,
            };
            if matches!(cell, Static(..)) {
                MetricPlan::StaticTone(key)
            } else {
                MetricPlan::Grid(key)
            }
        } else if matches!(cell, HistoryStatic(..) | HistoryGain(..)) {
            if recipe.frames.get() != 3 * u64::from(rate)
                || recipe.actual_hz.fract() != 0.
                || recipe.actual_hz < 1.
            {
                return Err("Not a coherent history point");
            }
            MetricPlan::History {
                bin: recipe.actual_hz as usize,
            }
        } else {
            kind
        };
        let metric = if matches!(cell, Single(Smpte | TwinTone)) {
            let k = if cell == Single(Smpte) {
                ImdDesignRecipe::LowHighSidebands
            } else {
                ImdDesignRecipe::ClosePairDifference
            };
            MetricPlan::PairProjection(k, f64::from(recipe.level_cdbfs) / 100.)
        } else if cell == Single(Alias) {
            MetricPlan::FoldProjection {
                peak: f64::from(recipe.level_cdbfs) / 100.,
                ceiling,
            }
        } else {
            metric
        };
        let main = Arc::new(program.into_table());
        let pink = pink.map(|q| Arc::new(q.into_table()));
        let mut tables = vec![];
        let mut schedule = vec![];
        for i in 0..cell.repeats() {
            let (table, treatment) = match &pink {
                Some(alt) if i >= 3 => (alt, Treatment::LoudHistory),
                Some(_) => (&main, Treatment::QuietHistory),
                None => (&main, Treatment::Main),
            };
            let n = table.samples().len();
            let offset = if cell == Single(Sync) {
                0
            } else {
                table.sync_frames()
            };
            if n.checked_sub(offset).map(|f| f as u64) != Some(recipe.frames.get()) {
                return Err("Inconsistent program coverage");
            }
            schedule.push(PlannedTake {
                channel: usize::from(cell == Single(Right)),
                digest: table.program_digest(),
                interval: offset..n,
                treatment,
            });
            tables.push(Arc::clone(table));
        }
        let q = FixedProgram {
            id: plan,
            tables,
            schedule,
            metric,
            controls: ControlEvidence::default(),
        };
        q.validate(spec).ok_or("No bounded capture for format")?;
        Ok((q, recipe))
    }
}

use kirin_measure::measure_processing_load::{auto_cpu_expected_blocks, ProcessingLoadSummary};
#[derive(Clone, Default)]
pub(super) struct PassiveTiming {
    // The third Pink acquisition is the sole reference, fixed in advance.
    // Receipt, frames of the written take, and what its callbacks showed.
    last: Option<(u64, u64, Result<ProcessingLoadSummary, u8>)>,
    source: Option<(u32, Id, ProcessingLoadSummary, u64)>,
    fault: u8,
    accepted: Option<u32>,
}

impl Journey {
    pub(in super::super) fn note_timing(
        &mut self,
        receipt: u64,
        window_frames: u64,
        timing: Result<ProcessingLoadSummary, u8>,
    ) {
        if self
            .pending
            .as_ref()
            .is_some_and(|t| t.recipe.cell == Cell::Single(Family::Pink))
        {
            self.timing.last = Some((receipt, window_frames, timing));
        }
    }
    pub(super) fn attach_timing(&mut self, out: &mut ResultPoint) {
        self.timing.fault = 5;
        self.timing.source = None;
        let Some((id, window, load)) = self.timing.last.take() else {
            return;
        };
        if out.count != 3 || out.kind != 13 || out.receipt != id {
            return;
        }
        match load {
            Ok(v)
                if window >= out.frames
                    && auto_cpu_expected_blocks(window, v.frames) == Some(v.observations)
                    && v.frames == self.first.pair.pre.host.frames
                    && v.sample_rate_hz == self.first.pair.pre.host.rate =>
            {
                let Some(take) = Id::new(id) else {
                    return;
                };
                // Kind 13 normally owns only curve. Levels are a side
                // observation, not eligible for replay or display on their own.
                out.levels[0] = [
                    v.median_ms,
                    v.p99_ms,
                    v.observations as f64,
                    f64::from(v.frames),
                    f64::from(v.sample_rate_hz),
                ];
                // The blocks were counted over this length, marker included.
                out.levels[1][0] = window as f64;
                self.timing.source = Some((out.ordinal, take, v, window));
                self.timing.fault = 0;
            }
            Err(code) => self.timing.fault = code,
            _ => {}
        }
    }
    fn accept_timing(&mut self) -> Option<bool> {
        // The reading stays: a list that goes back measures CPU from the same Pink.
        let Some((ordinal, receipt, s, window)) = self.timing.source else {
            return Some(false);
        };
        let source = session::PointId {
            run: Id::new(self.first.pair.run)?,
            ordinal,
        };
        match self
            .session
            .accept_load(self.owner, self.cursor, source, receipt, s, window)
        {
            Advance::More | Advance::Complete => {
                self.timing.accepted = Some(self.cursor);
                Some(true)
            }
            Advance::Rejected => {
                self.timing.fault = 5;
                Some(false)
            }
            Advance::Stopped => None,
        }
    }
    pub(super) fn timing_flags(&self, ordinal: u32) -> u32 {
        // One event on the transition past CPU. Later refinements have
        // a larger ordinal. The low 6 bits retain their previous meaning.
        if let Some(index) = self.timing.accepted.filter(|&i| ordinal < i) {
            return index << 9;
        }
        if self.gaps & 2 != 0 {
            return u32::from(if self.timing.fault == 0 {
                5
            } else {
                self.timing.fault
            }) << 6;
        }
        0
    }
    pub(in super::super) fn next(&mut self) -> Option<Option<FixedProgram>> {
        if self.pending.is_some() {
            return None;
        }
        loop {
            if self.session.state() == Advance::Complete {
                return Some(None);
            }
            let cell = self.session.next_cell()?;
            self.cursor = self.cursor.checked_add(1)?;
            // Hard upper bound for one finite action. Refinement is generated
            // exactly once by AutoSession, not by receipt callbacks.
            if self.cursor > 16384 {
                return None;
            }
            if cell == Cell::Single(Family::Cpu) && self.accept_timing()? {
                continue;
            }
            match self.resolve(cell) {
                Ok((q, r)) => {
                    let t = self.session.next_recipe(r)?;
                    if t.point.run.get() != self.first.pair.run || t.point.ordinal != self.cursor {
                        return None;
                    }
                    self.pending = Some(t);
                    return Some(Some(q));
                }
                Err((absent, reason)) => {
                    self.unfound = self.unfound.checked_add(u32::from(absent.is_some()))?;
                    self.gaps |= controls::reason(cell);
                    let reason = if cell == Cell::Single(Family::Cpu) {
                        match self.timing.fault {
                            1 => "CPU STATE UNKNOWN OFFLINE",
                            2 => "CPU STATE UNKNOWN THREAD",
                            3 => "CPU STATE UNKNOWN LOOKAHEAD",
                            4 => "CPU STATE UNKNOWN COUNT",
                            _ => "CPU STATE UNKNOWN BLOCK",
                        }
                    } else {
                        reason
                    };

                    self.missing = self.missing.checked_add(1)?;
                    if !matches!(
                        self.session.unavailable_before_prepare(cell, reason.into()),
                        Advance::More | Advance::Complete
                    ) {
                        return None;
                    }
                }
            }
        }
    }
}

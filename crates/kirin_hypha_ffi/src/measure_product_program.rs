//! Immutable product request carried from POST. No mutable borrowed UI state
//! survives preparation. Unknown routes and waveforms are not substituted.
use super::{
    body::FixedProgram, handoff::Schedule, Arc, KirinSignalTrialOwner, NonZeroU64 as Id, Prepared,
};
use crate::measure_display_ffi::recipes::{
    ControlEvidence, MetricPlan, ObservedTiming, PlannedTake, Reading, Treatment,
};
use kirin_measure::{
    measure_auto_inventory::session::AutoPlan,
    measure_offline::{harmonics::Repeatability, level_frequency::GridKey},
    measure_probe_delay::DelayReading,
    measure_probe_signal::{Probe, ProbePlan},
};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Descriptor {
    id: u64,
    seed: u64,
    hz: f64,
    peak: f64,
    frames: u32,
    repeats: u32,
    wave: u32,
    purpose: u32,
    digest: [u8; 32],
}
impl Descriptor {
    /// An AUTO request names its list in `purpose`: 0 quick, 1 full.
    pub(super) fn auto_plan(&self) -> Option<AutoPlan> {
        AutoPlan::from_wire(self.purpose & !2)
    }
    /// AUTO only: continue the parked list instead of starting a new one.
    pub(super) fn resumes(&self) -> bool {
        self.purpose & 2 != 0
    }
    fn replay(&self, spec: &Prepared, limit: i16) -> Option<FixedProgram> {
        use kirin_measure::measure_auto_inventory::session::{Cell, Family};
        let fs = spec.pair.pre.host.rate;
        let peak = self.peak * 100.;
        if !self.peak.is_finite()
            || !self.hz.is_finite()
            || !(-12000.0..=0.0).contains(&peak)
            || self.digest == [0; 32]
            || self.id != spec.pair.plan
            || self.repeats != 3
        {
            return None;
        }
        let peak = peak.round() as i16;
        let cell = match self.purpose {
            11 if (20.0..=20000.0).contains(&self.hz) => {
                let x = (6. * (self.hz / 20.).log2()).round() as u8;
                if x > 60 {
                    return None;
                }
                Cell::Gain(x, peak)
            }
            12 => Cell::Static(peak),
            40 => Cell::Single(Family::Smpte),
            41 => Cell::Single(Family::TwinTone),
            42 => Cell::Single(Family::Alias),
            19 => Cell::Single(Family::Step),
            26 => Cell::Single(Family::Burst),
            27 => Cell::Single(Family::Harmonics18),
            28 => Cell::Single(Family::Harmonics6),
            32 => Cell::Single(Family::Left),
            33 => Cell::Single(Family::Right),
            34 => Cell::Single(Family::Mid),
            35 => Cell::Single(Family::Side),
            21 => Cell::Single(Family::AttackRelease),
            23 => Cell::Single(Family::Sweep),
            25 => Cell::Single(Family::HarmonicSweep),
            13 => Cell::Single(Family::Pink),
            14 => Cell::Single(Family::TruePeak),
            16 => Cell::Single(Family::Loudness),
            17 => Cell::Single(Family::TruePeakPair),
            _ => return None,
        };
        let (q, r) = super::auto::Journey::compile(
            spec,
            f64::from(limit) / 100.,
            self.seed,
            Id::new(self.id)?,
            fs,
            cell,
            true,
            matches!(cell, Cell::Static(_)) && self.frames == fs,
        )
        .ok()?;
        if r.program_digest != self.digest
            || r.frames.get() != u64::from(self.frames)
            || r.level_cdbfs != peak
            || r.actual_hz != self.hz
            || r.plan.get() != self.id
        {
            return None;
        }
        Some(q)
    }
    pub(super) fn resolve(&self, p: &Prepared, limit: i16) -> Option<FixedProgram> {
        if self.purpose >= 10 {
            return self.replay(p, limit);
        }
        if self.digest != [0; 32] {
            return None;
        }
        let rate = p.pair.pre.host.rate;
        let peak_dbfs = self.peak;
        let hz = self.hz;
        let frames = self.frames;
        if !(8000..=384000).contains(&rate)
            || p.pair.plan != self.id
            || !peak_dbfs.is_finite()
            || peak_dbfs < -60.
            || peak_dbfs > f64::from(limit) / 100.
            || !hz.is_finite()
            || frames == 0
            || frames > rate * 6
        {
            return None;
        }
        let (probe, metric) = match (self.purpose, self.wave, self.repeats) {
            (1, 1, 3) => {
                let cycles = hz * f64::from(frames) / f64::from(rate);
                let scaled = peak_dbfs * 1000.;
                if (cycles - cycles.round()).abs() > 1e-9
                    || cycles < 1.
                    || hz >= f64::from(rate) * 0.45
                    || (scaled - scaled.round()).abs() > 1e-8
                {
                    return None;
                }
                (
                    Probe::Sine {
                        hz,
                        frames,
                        peak_dbfs,
                    },
                    MetricPlan::Grid(GridKey {
                        bin: cycles.round() as usize,
                        input_mdbfs: scaled.round() as i32,
                    }),
                )
            }
            (2, wave, 1) => {
                let quantum = (rate + 5) / 10;
                if frames < quantum * 4 || !frames.is_multiple_of(quantum) {
                    return None;
                }
                let probe = match wave {
                    1 => Probe::Sine {
                        hz,
                        frames,
                        peak_dbfs,
                    },
                    2 if hz == 0. => Probe::Pink { frames, peak_dbfs },
                    _ => return None,
                };
                (probe, MetricPlan::Level)
            }
            _ => return None,
        };
        let table = Arc::new(
            ProbePlan {
                rate_hz: rate,
                seed: self.seed,
                sync_peak_dbfs: Some(-60.),
                probe,
            }
            .build_offline()
            .ok()?,
        );
        if table.samples().len() != table.sync_frames() + frames as usize {
            return None;
        }
        let take = PlannedTake {
            digest: table.program_digest(),
            channel: 0,
            interval: table.sync_frames()..table.samples().len(),
            treatment: Treatment::Main,
        };
        let q = FixedProgram {
            id: Id::new(self.id)?,
            tables: vec![table; self.repeats as usize],
            schedule: vec![take; self.repeats as usize],
            metric,
            controls: ControlEvidence::default(),
        };
        q.validate(p)?;
        Some(q)
    }
}

/// Copied out once under the same registry lock before the owner is released.
/// Receipt rather than an editable label binds the point to its native trial.
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct ResultPoint {
    pub run: u64,
    pub plan: u64,
    pub receipt: u64,
    pub generation: u64,
    pub value: f64,
    pub low: f64,
    pub high: f64,
    pub hz: f64,
    pub kind: u32,
    pub count: u32,
    pub session: u64,
    pub seed: u64,
    pub frames: u64,
    pub peak: f64,
    pub ordinal: u32,
    pub measured: u32,
    pub total: u32,
    pub missing: u32,
    pub finished: u32,
    pub qualifier: u32,
    pub digest: [u8; 32],
    pub measured_input: f64,
    pub levels: [[f64; 5]; 3],
    pub curve: [[f64; 11]; 32],
    pub gaps: u32,
    pub projection_count: u32,
    /// Of `missing`: recipes that offered nothing to measure.
    pub unfound: u32,
    /// Planned time of the items not finished yet, for the screen only.
    pub remaining_ms: u32,
    pub folds: [[f32; 32]; 32],
}

impl ResultPoint {
    pub(super) fn pink(
        &mut self,
        rows: &kirin_measure::measure_probe_response::pink::PinkResponse,
        kind: u32,
    ) -> Option<()> {
        let (minimum, low, missing) = rows.summary()?;
        self.kind = kind;
        self.qualifier = u32::from(low > 0) | (u32::from(missing > 0) << 1);
        self.value = minimum;
        super::spectral::pink(self, rows);
        self.low = minimum;
        self.high = minimum;
        Some(())
    }
    // Publish only an inventory of actual response intervals at this step.
    // Gain and phase lines require their same-action coherence witness first.
    pub(super) fn sweep(
        &mut self,
        runs: &[kirin_measure::measure_probe_response::QualifiedSweepObservation; 3],
        gain: &[kirin_measure::measure_probe_response::RepeatedGain],
        kind: u32,
    ) -> Option<()> {
        use kirin_measure::measure_probe_response::RepeatedGain;
        if runs.iter().any(|v| v.bins().len() != gain.len()) {
            return None;
        }
        let (mut measured, mut valid, mut total) = (0u32, 0u32, 0u32);
        for (i, (bin, g)) in runs[0].bins().iter().zip(gain).enumerate() {
            if !(20.0..=20000.).contains(&bin.hz) {
                continue;
            }
            total += 1;
            if matches!(g, RepeatedGain::Measured { .. }) {
                measured += 1;
                if runs
                    .iter()
                    .all(|x| x.bins()[i].phase_radians.is_some_and(f64::is_finite))
                {
                    valid += 1;
                }
            }
        }
        if total == 0 {
            return None;
        }
        self.kind = kind;
        self.value = f64::from(measured);
        self.low = f64::from(valid);
        self.high = f64::from(total);
        self.qualifier = u32::from(measured != total || valid != total);
        Some(())
    }

    pub(super) fn levels(
        &mut self,
        trials: &[[f64; 4]; 3],
        rate: u32,
        m: &crate::measure_display_ffi::recipes::ObservedMetrics,
    ) -> Option<()> {
        if self.count != 3 || !trials.iter().flatten().all(|v| v.is_finite()) {
            return None;
        }
        let mut order = [0usize, 1, 2];
        let change = |i: usize| trials[i][1] - trials[i][0];
        order.sort_by(|a, b| change(*a).total_cmp(&change(*b)));
        [self.low, self.value, self.high] = order.map(change);
        if !(8_000..=384_000).contains(&rate) || m.receipts.len() != 3 {
            return None;
        }
        let origin = m.receipts[0].body_first;
        for (i, r) in m.receipts.iter().enumerate() {
            let offset = r.body_first.checked_sub(origin)?;
            if offset < 0 || (i != 0 && r.body_first <= m.receipts[i - 1].body_first) {
                return None;
            }
            self.levels[i] = [
                1000. * offset as f64 / f64::from(rate),
                trials[i][0],
                trials[i][1],
                trials[i][2],
                trials[i][3],
            ];
        }
        self.qualifier = order[1] as u32;
        Some(())
    }
    /// Delay: the value is where the takes were read; low and high are what
    /// was seen. Qualifier 1: the takes differ; 2: two arrivals.
    pub(super) fn sync(&mut self, read: &DelayReading, kind: u32) -> Option<()> {
        if ![read.middle, read.low, read.high]
            .iter()
            .all(|x| x.is_finite())
        {
            return None;
        }
        self.kind = kind;
        [self.low, self.value, self.high] = [read.low, read.middle, read.high];
        self.qualifier = match (
            read.single(),
            read.two_arrivals,
            read.frequency_varying,
            read.frequency_unread,
        ) {
            (Some(_), _, _, _) => 0,
            (None, true, _, _) => 2,
            (None, false, _, true) => 4,
            (None, false, true, false) => 3,
            (None, false, false, false) => 1,
        };
        // One number whose fraction is not proven: the screen says whole samples.
        // The saved value keeps its digits.
        self.levels[0][1] = f64::from(u8::from(self.qualifier == 0 && !read.fraction_held));
        Some(())
    }
    // Measurement display gate only: keep the original internal capture lag.
    pub(super) fn sync_clock(&mut self, m: &crate::measure_display_ffi::recipes::ObservedMetrics) {
        use kirin_measure::measure_probe_delay::clock_trend::{classify, Trend};
        if self.qualifier != 0 {
            return;
        } // preserve existing physical ranges/reasons
        let coordinates = m
            .receipts
            .iter()
            .map(|r| (r.body_first, r.lag_samples))
            .collect::<Vec<_>>();
        if classify(&coordinates) != Trend::Stable {
            self.qualifier = 5;
            self.value = 0.;
            self.low = 0.;
            self.high = 0.;
        }
    }
    pub(super) fn time_step(
        &mut self,
        percent: [f64; 3],
        ms: Option<[f64; 3]>,
        curve: Option<&[[f64; 6]; 32]>,
        kind: u32,
    ) -> Option<()> {
        if let Some(wave) = curve {
            for (row, w) in self.curve.iter_mut().zip(wave) {
                row[..6].copy_from_slice(w);
            }
        }
        if !percent.iter().all(|x| x.is_finite() && *x >= 0.)
            || percent[0] > percent[1]
            || percent[1] > percent[2]
        {
            return None;
        }
        self.kind = kind;
        [self.low, self.value, self.high] = percent;
        if let Some(times) = ms {
            if !times.iter().all(|x| x.is_finite() && *x >= 0.)
                || times[0] > times[1]
                || times[1] > times[2]
            {
                return None;
            }
            self.qualifier = 1;
            self.levels[0][..3].copy_from_slice(&times);
        }
        Some(())
    }

    /// Kind 49: the gain did not move with the level. Median and spread in dB.
    pub(super) fn gain_unchanged(&mut self, mut change: [f64; 3]) {
        change.sort_by(f64::total_cmp);
        self.kind = 49;
        [self.low, self.value, self.high] = change;
    }
    pub(super) fn dynamic(&mut self, times: &ObservedTiming, kind: u32) -> Option<()> {
        if let Some(rms) = times.rms.as_deref() {
            for (row, window) in self.curve.iter_mut().zip(rms) {
                row[..4].copy_from_slice(window);
            }
        }
        self.kind = kind;
        // Qualifier bits 0-3: the metric varies. 4-5: the direction was not
        // read (no numbers, not zero). 6-9: only an upper limit is known.
        self.qualifier |= u32::from(times.missing) << 4 | u32::from(times.below) << 6;
        let mut shown = false;
        for i in 0..4 {
            if times.missing & (1 << (i / 2)) != 0 {
                continue;
            }
            let mut first = [0, 1, 2].map(|k| times.crossings[k][i]);
            let last = [0, 1, 2].map(|k| times.settled_by[k][i]);
            if !first.iter().chain(&last).all(|x| x.is_finite() && *x > 0.) {
                return None;
            }
            first.sort_by(f64::total_cmp);
            let latest = last.into_iter().fold(0., f64::max);
            let values = if times.below & (1 << i) != 0 {
                [latest; 3]
            } else {
                [first[0], first[1], latest]
            };
            let tolerance = if i < 2 { 0.1 } else { 1. };
            if values[2] - values[0] > tolerance {
                self.qualifier |= 1u32 << i;
            }
            for (j, value) in values.into_iter().enumerate() {
                self.levels[j][i] = value;
            }
            if !shown && i % 2 == 0 {
                [self.low, self.value, self.high] = values;
                shown = true;
            }
        }
        shown.then_some(())
    }
    // Same three captures as gain. A missing harmonic, a numerical floor and
    // a genuine observed 0 dB are different outcomes. No THD+N attribution.
    /// A limit travels in the value's place; qualifier 3 says it is one.
    pub(super) fn distortion(
        &mut self,
        reading: &Repeatability,
        limit_db: Option<f64>,
        rate: u32,
    ) -> Option<()> {
        let band = (f64::from(rate) / 2.).min(20000.);
        if !self.hz.is_finite() || self.hz < 20. || self.hz > band {
            return None;
        }
        self.levels[0][2] = band;
        self.qualifier = match *reading {
            Repeatability::Measured { db, spread_db }
                if db.is_finite() && spread_db.is_finite() && spread_db >= 0. =>
            {
                self.levels[0][0] = db;
                self.levels[0][1] = spread_db;
                1
            }
            Repeatability::Varying { min_db, max_db }
                if min_db.is_finite() && max_db.is_finite() && min_db <= max_db =>
            {
                self.levels[0][0] = min_db;
                self.levels[0][1] = max_db;
                2
            }
            Repeatability::BelowFloor => {
                self.levels[0][0] = limit_db.unwrap_or(0.);
                3
            }
            Repeatability::OutOfRange => 4,
            Repeatability::NotMeasured => 0,
            _ => return None,
        };
        Some(())
    }
}
#[path = "measure_product_level_gain.rs"]
mod level_gain;
#[path = "measure_product_result_read.rs"]
mod result_read;

#[cfg(test)]
#[path = "measure_product_known_signal_tests.rs"]
mod known_signal_plans;

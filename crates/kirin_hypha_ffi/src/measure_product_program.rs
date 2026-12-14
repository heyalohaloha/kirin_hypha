//! Immutable product request carried from POST. No mutable borrowed UI state
//! survives preparation. Unknown routes and waveforms are not substituted.
use super::{body::FixedProgram, handoff::Schedule, Arc, KirinSignalTrialOwner, NonZeroU64 as Id, Prepared};
use crate::measure_display_ffi::recipes::{ControlEvidence, MetricPlan, PlannedTake, Reading, Treatment};
use kirin_measure::{
    measure_offline::{harmonics::Repeatability, level_frequency::GridKey},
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
        let (q, r) =
            super::auto::Journey::compile(spec, f64::from(limit) / 100., self.seed, Id::new(self.id)?, fs, cell, true)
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
                    Probe::Sine { hz, frames, peak_dbfs },
                    MetricPlan::Grid(GridKey {
                        bin: cycles.round() as usize,
                        input_mdbfs: scaled.round() as i32,
                    }),
                )
            }
            (2, wave, 1) => {
                let quantum = (rate + 5) / 10;
                if frames < quantum * 4 || frames % quantum != 0 {
                    return None;
                }
                let probe = match wave {
                    1 => Probe::Sine { hz, frames, peak_dbfs },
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
                if runs.iter().all(|x| x.bins()[i].phase_radians.is_some_and(f64::is_finite)) {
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
        if !percent.iter().all(|x| x.is_finite() && *x >= 0.) || percent[0] > percent[1] || percent[1] > percent[2] {
            return None;
        }
        self.kind = kind;
        [self.low, self.value, self.high] = percent;
        if let Some(times) = ms {
            if !times.iter().all(|x| x.is_finite() && *x >= 0.) || times[0] > times[1] || times[1] > times[2] {
                return None;
            }
            self.qualifier = 1;
            self.levels[0][..3].copy_from_slice(&times);
        }
        Some(())
    }

    pub(super) fn dynamic(&mut self, times: &[[f64; 4]; 3], rms: Option<&[[f64; 4]; 32]>, kind: u32) -> Option<()> {
        if let Some(rms) = rms {
            for (row, window) in self.curve.iter_mut().zip(rms) {
                row[..4].copy_from_slice(window);
            }
        }
        if !times.iter().flatten().all(|x| x.is_finite() && *x > 0.) {
            return None;
        }
        self.kind = kind;
        for i in 0..4 {
            let mut values = [times[0][i], times[1][i], times[2][i]];
            values.sort_by(f64::total_cmp);
            if i == 0 {
                [self.low, self.value, self.high] = values;
            }
            for (j, value) in values.into_iter().enumerate() {
                self.levels[j][i] = value;
            }
            let tolerance = if i < 2 { 0.1 } else { 1. };
            if values[2] - values[0] > tolerance {
                self.qualifier |= 1u32 << i;
            }
        }
        Some(())
    }
    // Same three captures as gain. A missing harmonic, a numerical floor and
    // a genuine observed 0 dB are different outcomes. No THD+N attribution.
    pub(super) fn distortion(&mut self, reading: &Repeatability, rate: u32) -> Option<()> {
        let band = (f64::from(rate) / 2.).min(20000.);
        if !self.hz.is_finite() || self.hz < 20. || self.hz > band {
            return None;
        }
        self.levels[0][2] = band;
        self.qualifier = match *reading {
            Repeatability::Measured { db, spread_db } if db.is_finite() && spread_db.is_finite() && spread_db >= 0. => {
                self.levels[0][0] = db;
                self.levels[0][1] = spread_db;
                1
            }
            Repeatability::Varying { min_db, max_db } if min_db.is_finite() && max_db.is_finite() && min_db <= max_db => {
                self.levels[0][0] = min_db;
                self.levels[0][1] = max_db;
                2
            }
            Repeatability::BelowFloor => 3,
            Repeatability::OutOfRange => 4,
            Repeatability::NotMeasured => 0,
            _ => return None,
        };
        Some(())
    }
}
fn read_result(owner: &KirinSignalTrialOwner) -> Option<ResultPoint> {
    let p = owner.product.as_ref()?;
    if owner.control.stopped {
        return None;
    }
    if p.automatic == 1 {
        return p.phase.report.filter(|r| {
            r.receipt == p.spec.pair.take
                && r.plan == p.spec.pair.plan
                && r.session != 0
                && r.ordinal != 0
                && r.run == p.spec.pair.run
                && r.generation == p.spec.pair.generation
                && [r.value, r.low, r.high, r.hz, r.peak].into_iter().all(f64::is_finite)
        });
    }
    let Schedule::Finished(metrics) = &p.phase.schedule else {
        return None;
    };
    let last = metrics.receipts.last()?;
    if metrics.ticket != p.binding.ticket()
        || metrics.route != p.binding.trial().route
        || metrics.recipe_id.get() != p.spec.pair.plan
        || last.id.get() != p.spec.pair.take
    {
        return None;
    }
    let mut out = ResultPoint {
        run: p.spec.pair.run,
        plan: p.spec.pair.plan,
        receipt: last.id.get(),
        generation: p.spec.pair.generation,
        count: metrics.receipts.len() as u32,
        ..Default::default()
    };
    match &metrics.reading {
        Reading::Sync { lag_samples } if out.count == 3 => {
            out.kind = 4;
            out.value = *lag_samples;
        }
        Reading::Levels { trials, true_peak } if out.count == 3 => {
            out.levels(trials, p.spec.pair.pre.host.rate, metrics)?;
            out.kind = if *true_peak { 6 } else { 5 };
        }
        Reading::Pink(rows) if out.count == 3 => {
            if rows.ticket != metrics.ticket || !rows.capture.iter().copied().eq(metrics.receipts.iter().map(|c| c.id)) {
                return None;
            }
            out.pink(rows, 7)?;
        }
        Reading::Excess(Some(_)) if out.count == 3 => super::auto::controls::excess(&mut out, &metrics.reading, None)?,
        Reading::Excess(None) if out.count == 3 => out.kind = 43,
        Reading::UnqualifiedSweep if out.count == 3 => out.kind = 14,
        Reading::Column(Some(rows)) if out.count == 3 => super::spectral::column(&mut out, rows, 32)?,
        Reading::Column(None) if out.count == 3 => out.kind = 36,
        Reading::ToneGroup(Some(tones)) if out.count == 3 => super::auto::controls::pack(&mut out, tones, 27)?,
        Reading::ToneGroup(None) if out.count == 3 => out.kind = 31,
        Reading::Orders(rows) if out.count == 3 => super::spectral::harmonics(&mut out, rows, 15)?,
        Reading::Sweep { observations, gain, .. } if out.count == 3 => out.sweep(observations, gain, 13)?,
        Reading::StaticGap(input, spread) if out.count == 3 => {
            out.kind = 8;
            out.measured_input = *input;
            if let Some([min, max]) = *spread {
                out.low = min;
                out.high = max;
                out.qualifier = 1;
            }
        }
        Reading::TimeStep(Some(x)) if out.count == 3 => {
            out.time_step(x.percent, x.milliseconds, x.waveform.as_deref(), 9)?
        }
        Reading::TimeStep(None) if out.count == 3 => out.kind = 10,
        Reading::AttackRelease(Some(times)) if out.count == 3 => out.dynamic(&times.crossings, times.rms.as_deref(), 11)?,
        Reading::AttackRelease(None) if out.count == 3 => out.kind = 12,
        Reading::Grid(g) if out.count == 3 => {
            out.hz = g.hz;
            out.measured_input = g.measured_pre_peak_dbfs;
            out.distortion(&g.thd, p.spec.pair.pre.host.rate)?;
            match g.gain {
                Repeatability::Measured { db, .. } => {
                    out.kind = 1;
                    out.value = db;
                    out.low = db;
                    out.high = db;
                }
                Repeatability::Varying { min_db, max_db } => {
                    out.kind = 2;
                    out.low = min_db;
                    out.high = max_db;
                    // Report the observed median, not the midpoint of a range.
                    let mut actual = [0.; 3];
                    for (i, v) in metrics.receipts.iter().enumerate() {
                        actual[i] = v.gain_db?;
                    }
                    actual.sort_by(f64::total_cmp);
                    out.value = actual[1];
                }
                _ => return None,
            }
        }
        Reading::Level { sent, returned } if out.count == 1 => {
            out.kind = 3;
            out.low = sent.final_lufs_m?;
            out.high = returned.final_lufs_m?;
            out.value = out.high - out.low;
        }
        _ => return None,
    }
    if metrics.limited_floor && matches!(out.kind, 13 | 15 | 32) {
        out.gaps |= 32;
    }
    [out.hz, out.value, out.low, out.high]
        .iter()
        .all(|x| x.is_finite())
        .then_some(out)
}

/// # Safety
/// Quiesced native trial with an exclusively writable, full-sized POD output.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_result(
    owner: *const KirinSignalTrialOwner,
    point: *mut ResultPoint,
    bytes: u32,
) -> u8 {
    if point.is_null() || !point.is_aligned() || bytes as usize != std::mem::size_of::<ResultPoint>() {
        return 0;
    }
    let Some(p) = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| read_result(unsafe { owner.as_ref() }?)))
        .ok()
        .flatten()
    else {
        return 0;
    };
    unsafe { point.write(p) };
    1
}

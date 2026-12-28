//! Build exactly one finite capture at a time, never on the callback.
//! A deterministic source waveform is not approval, output or capture evidence.
use super::{
    amplitude, chirp, max_body_frames, set_peak, ProbeError, ProbePlan, ProbeTable,
    RESPONSE_SWEEP_RATE_FRACTION, SYNC_FRAMES,
};
use crate::measure_purpose_plan::{
    alias::FoldStimulusPlan,
    burst::TimeBurstPlan,
    history::{HistoryCondition, HistoryStimulusPlan},
    imd::{ImdDesignRecipe, ImdStimulus},
    peak::{PeakLane, QuarterRatePeakPlan},
    stereo::{StereoStimulusAxis, StereoStimulusBasis, StereoSweepPlan},
    time::DynamicsTimingPlan,
};
use std::num::{NonZeroU32, NonZeroU64, NonZeroU8};
use std::ops::Range;
#[path = "measure_fold_margin.rs"]
pub mod fold_margin;
#[path = "measure_auto_low_program.rs"]
pub mod low;
#[path = "measure_stimulus_segments.rs"]
pub mod segments;

#[derive(Clone, Copy, Debug)]
pub enum Body<'a> {
    Source(ProbePlan<'a>),
    Synchronize,
    Stereo(StereoStimulusAxis),
    Peak(PeakLane, u32),
    MonoPeak(u32),
    Fold {
        frames: u32,
        bin: u32,
        order: u32,
    },
    Dynamics {
        carrier: u32,
        levels: [f64; 2],
        repeats: NonZeroU8,
    },
    Burst {
        before: NonZeroU32,
        after: NonZeroU32,
    },
    History {
        probe: ProbePlan<'a>,
        seed: u64,
        condition: HistoryCondition,
    },
    Intermodulation {
        kind: ImdDesignRecipe,
        frames: u32,
        control: ImdStimulus,
    },
}
#[derive(Clone, Copy, Debug)]
pub struct ResolvedRecipe<'a> {
    pub id: NonZeroU64,
    pub rate_hz: u32,
    pub peak_dbfs: f64,
    pub ceiling_dbfs: f64,
    pub sync_dbfs: Option<f64>,
    pub body: Body<'a>,
}
#[derive(Debug)]
pub struct StimulusProgram {
    recipe_id: NonZeroU64,
    digest: [u8; 32],
    table: ProbeTable,
    parts: Box<[Range<usize>]>,
}
impl StimulusProgram {
    pub fn id(&self) -> NonZeroU64 {
        self.recipe_id
    }
    pub fn digest(&self) -> [u8; 32] {
        self.digest
    }
    pub fn table(&self) -> &ProbeTable {
        &self.table
    }
    pub fn segments(&self) -> &[Range<usize>] {
        &self.parts
    }
    pub fn into_table(self) -> ProbeTable {
        self.table
    }
}
pub fn compile_stimulus(plan: &ResolvedRecipe<'_>) -> Result<StimulusProgram, ProbeError> {
    let rate = plan.rate_hz;
    if !(8000..=384000).contains(&rate) {
        return Err(ProbeError::InvalidRate);
    }
    let peak = plan.peak_dbfs;
    let ceiling = plan.ceiling_dbfs;
    let cap = amplitude(ceiling)? as f32;
    amplitude(peak)?;
    if peak > ceiling || plan.sync_dbfs.is_some_and(|s| s > ceiling) {
        return Err(ProbeError::InvalidLevel);
    }
    let mut left = Vec::new();
    if let Some(sync) = plan.sync_dbfs {
        left.resize(SYNC_FRAMES as usize, 0.0);
        chirp(
            &mut left,
            rate,
            100.,
            f64::from(rate) * RESPONSE_SWEEP_RATE_FRACTION,
            0.005,
        );
        set_peak(&mut left, sync)?;
    }
    let sync_frames = left.len();
    let mut right = None;
    let mut parts = Vec::new();
    if sync_frames != 0 {
        parts.push(0..sync_frames);
    }
    let bad = ProbeError::InvalidFrames;
    let pair = |left: &mut Vec<f32>, lanes: Box<[[f32; 2]]>| {
        let mut r = left.clone();
        for &[a, b] in lanes.iter() {
            left.push(a);
            r.push(b);
        }
        Some(r.into_boxed_slice())
    };
    match plan.body {
        Body::Synchronize if sync_frames == 0 => return Err(bad),
        Body::Synchronize => {}
        Body::Source(source) => {
            if source.rate_hz != rate || source.sync_peak_dbfs.is_some() {
                return Err(bad);
            }
            left.extend_from_slice(source.build_offline()?.samples());
            if let super::Probe::Steps { steps, .. } = source.probe {
                let mut at = sync_frames;
                for step in steps {
                    let end = at + step.frames as usize;
                    parts.push(at..end);
                    at = end;
                }
            }
        }
        Body::Stereo(axis) => {
            use self::StereoStimulusAxis::*;
            let basis = match axis {
                Left | Right => StereoStimulusBasis::LeftRight,
                Mid | Side => StereoStimulusBasis::MidSide,
            };
            let wave = StereoSweepPlan::prepare(basis, rate, peak, ceiling).map_err(|_| bad)?;
            right = pair(&mut left, wave.render_pass_offline(axis).map_err(|_| bad)?);
        }
        Body::Peak(lane, count) => {
            let wave = QuarterRatePeakPlan::prepare(rate, count, peak, ceiling).map_err(|_| bad)?;
            right = pair(&mut left, wave.render_offline(lane));
        }
        Body::MonoPeak(count) => {
            let wave = QuarterRatePeakPlan::prepare(rate, count, peak, ceiling).map_err(|_| bad)?;
            left.extend_from_slice(&wave.render_mono_offline());
        }
        Body::Fold { frames, bin, order } => {
            let wave = FoldStimulusPlan::prepare(rate, frames, bin, order, peak, ceiling)
                .map_err(|_| bad)?;
            left.extend_from_slice(wave.render_offline().map_err(|_| bad)?.samples());
        }
        Body::Dynamics {
            carrier,
            levels,
            repeats,
        } => {
            let wave = DynamicsTimingPlan::prepare(rate, carrier, levels, ceiling, repeats)
                .map_err(|_| bad)?;
            let w = wave.body_windows();
            for window in [w.initial_low, w.attack_and_high, w.release_and_final_low] {
                parts.push(sync_frames + window.start as usize..sync_frames + window.end as usize);
            }
            left.extend_from_slice(wave.render_offline().map_err(|_| bad)?.samples());
        }
        Body::Burst { before, after } => {
            let wave =
                TimeBurstPlan::prepare(rate, peak, ceiling, before, after).map_err(|_| bad)?;
            let w = wave.windows();
            for window in [&w.baseline, &w.tone_body, &w.tail] {
                parts.push(sync_frames + window.start as usize..sync_frames + window.end as usize);
            }
            left.extend(wave.render_offline().iter().map(|&x| x as f32));
        }
        Body::History {
            probe,
            seed,
            condition,
        } => {
            if probe.rate_hz != rate || probe.sync_peak_dbfs.is_some() {
                return Err(bad);
            }
            let wave = HistoryStimulusPlan::prepare(probe, seed, ceiling).map_err(|_| bad)?;
            left.extend_from_slice(&wave.render_offline(condition));
            parts.extend(
                wave.windows()
                    .map(|s| s.start + sync_frames..s.end + sync_frames),
            );
        }
        Body::Intermodulation {
            kind,
            frames,
            control,
        } => {
            let wave = kind.prepare(rate, frames, peak).map_err(|_| bad)?;
            left.extend(wave.render_offline(control).iter().map(|&x| x as f32));
        }
    }
    if left.is_empty()
        || left.len() - sync_frames > max_body_frames(rate) as usize
        || right.as_ref().is_some_and(|r| r.len() != left.len())
    {
        return Err(bad);
    }
    if left
        .iter()
        .chain(right.iter().flatten())
        .any(|x| !x.is_finite() || x.abs() > cap)
    {
        return Err(ProbeError::InvalidLevel);
    }
    if left.len() > sync_frames && parts.last().map_or(0, |r| r.end) == sync_frames {
        parts.push(sync_frames..left.len());
    }
    if parts.first().map(|r| r.start) != Some(0)
        || parts.last().map(|r| r.end) != Some(left.len())
        || parts.iter().any(|part| part.is_empty())
        || parts.windows(2).any(|ab| ab[0].end != ab[1].start)
    {
        return Err(bad);
    }
    let table = ProbeTable {
        samples: left.into_boxed_slice(),
        right,
        sync_frames,
        rate_hz: rate,
    };
    Ok(StimulusProgram {
        recipe_id: plan.id,
        digest: table.program_digest(),
        table,
        parts: parts.into_boxed_slice(),
    })
}

impl ResolvedCell {
    /// Non-RT. Measure each body with its own timing reference, never promote permission.
    pub fn with_sync(mut self, rate: u32, ceiling_dbfs: f64) -> Result<Self, ProbeError> {
        use self::ProbeError::*;
        let cap = amplitude(ceiling_dbfs)? as f32;
        let level = ceiling_dbfs.min(-60.);
        let prefix = compile_stimulus(&ResolvedRecipe {
            id: self.recipe.plan,
            rate_hz: rate,
            peak_dbfs: level,
            ceiling_dbfs,
            sync_dbfs: Some(level),
            body: Body::Synchronize,
        })?;
        let marker = prefix.table.samples();
        let n = marker.len();
        let frames = self.recipe.frames.get();
        let prepend = |p: &mut StimulusProgram| -> Result<(), ProbeError> {
            let t = &mut p.table;
            if t.rate_hz != rate
                || t.sync_frames != 0
                || n != SYNC_FRAMES as usize
                || t.samples.len() as u64 != frames
            {
                return Err(InvalidFrames);
            }
            for lane in std::iter::once(&mut t.samples).chain(t.right.iter_mut()) {
                if lane.len() as u64 != frames
                    || lane.iter().any(|v| !v.is_finite() || v.abs() > cap)
                {
                    return Err(InvalidLevel);
                }
                *lane = [marker, &lane[..]].concat().into_boxed_slice();
            }
            t.sync_frames = n;
            p.parts = std::iter::once(0..n)
                .chain(p.parts.iter().map(|r| r.start + n..r.end + n))
                .collect();
            p.digest = t.program_digest();
            Ok(())
        };
        prepend(&mut self.program)?;
        if let Some(pink) = &mut self.pink {
            prepend(pink)?;
        }
        self.recipe.program_digest = self.program.digest();
        self.recipe.pink_history_digest = self.pink.as_ref().map(StimulusProgram::digest);
        let body = std::str::from_utf8(&self.recipe.definition).map_err(|_| InvalidFrames)?;
        let definition =
            serde_json::to_vec(&("hypha.sync.v1", level, n, self.program.segments(), body))
                .map_err(|_| InvalidFrames)?;
        if definition.len() > 4096 {
            return Err(InvalidFrames);
        }
        self.recipe.definition = definition.into_boxed_slice();
        Ok(self)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn safety_mark_is_200ms_without_measurement_body() {
        for hz in [44100, 48000, 88200, 96000, 176400, 192000] {
            let p = ProbeTable::safety_mark_offline(hz, -6000).unwrap();
            assert_eq!(p.samples().len(), hz as usize / 5);
            assert_eq!(p.sync_frames(), p.samples().len());
            assert!(p.samples().iter().all(|x| x.abs() <= 0.001001));
            assert!(p.samples().iter().any(|x| x.abs() > 0.00099));
        }
    }
    #[test]
    fn left_right_mid_side_write_exact_channels() {
        use self::StereoStimulusAxis::*;
        let mut hashes = std::collections::BTreeSet::new();
        for axis in [Left, Right, Mid, Side] {
            let recipe = ResolvedRecipe {
                id: NonZeroU64::new(1).unwrap(),
                rate_hz: 48000,
                peak_dbfs: -18.,
                ceiling_dbfs: -6.,
                sync_dbfs: None,
                body: Body::Stereo(axis),
            };
            let p = compile_stimulus(&recipe).unwrap();
            let left = p.table().samples();
            let right = p.table().right_samples().unwrap();
            assert_eq!(left.len(), right.len());
            assert!(left.iter().chain(right).any(|x| x.abs() > 0.1));
            assert!(left.iter().zip(right).all(|(&l, &r)| match axis {
                Left => r == 0.,
                Right => l == 0.,
                Mid => l == r,
                Side => l == -r,
            }));
            assert!(hashes.insert(p.digest()));
        }
    }
    #[test]
    fn locked_program_reproduces_native_sample_bits() {
        let seed = 712;
        let mut recipe = ResolvedRecipe {
            id: NonZeroU64::new(2).unwrap(),
            rate_hz: 48000,
            peak_dbfs: -18.,
            ceiling_dbfs: -6.,
            sync_dbfs: Some(-60.),
            body: Body::Source(ProbePlan {
                rate_hz: 48000,
                seed,
                sync_peak_dbfs: None,
                probe: super::super::Probe::Pink {
                    frames: 192000,
                    peak_dbfs: -18.,
                },
            }),
        };
        let a = compile_stimulus(&recipe).unwrap();
        let b = compile_stimulus(&recipe).unwrap();
        assert_eq!(a.digest(), b.digest());
        assert!(a
            .table()
            .samples()
            .iter()
            .zip(b.table().samples())
            .all(|(x, y)| x.to_bits() == y.to_bits()));
        assert_eq!(a.segments(), &[0..4096, 4096..196096]);
        recipe.body = Body::Dynamics {
            carrier: 1000,
            levels: [-30., -6.],
            repeats: NonZeroU8::new(3).unwrap(),
        };
        recipe.peak_dbfs = -6.;
        let d = compile_stimulus(&recipe).unwrap();
        assert_eq!(
            d.segments(),
            &[0..4096, 4096..100096, 100096..196096, 196096..292096]
        );
    }
}

pub use segments::{resolve_cell_for_layout, resolve_legacy_static_for_layout, ResolvedCell};

/// Resolve the existing recipe without a layout-specific adaptation.
pub fn resolve_cell(
    cell: crate::measure_auto_inventory::session::Cell,
    rate_hz: u32,
    recipe_id: NonZeroU64,
    seed: u64,
    ceiling_dbfs: f64,
) -> Result<ResolvedCell, ProbeError> {
    resolve_cell_for_layout(cell, rate_hz, recipe_id, seed, ceiling_dbfs, false)
}

#[cfg(test)]
mod dispatch_tests {
    use super::resolve_cell;
    use crate::measure_auto_inventory::session::{Cell, Family::*};
    use std::num::NonZeroU64;
    #[test]
    fn resolve_qualified_cells_from_one_finite_definition_each() {
        let id = NonZeroU64::new(5).unwrap();
        for cell in [
            Safety,
            Sync,
            Sweep,
            Pink,
            AttackRelease,
            Step,
            Burst,
            Harmonics18,
            Harmonics6,
            NoiseFloor,
            Thdn,
            Smpte,
            TwinTone,
            HarmonicSweep,
            Alias,
            Left,
            Right,
            Mid,
            Side,
            Loudness,
            TruePeak,
            TruePeakPair,
            Hardware,
        ]
        .map(Cell::Single)
        .into_iter()
        .chain([
            Cell::Static(-1200),
            Cell::Gain(30, -1800),
            Cell::HistoryGain(30, -1800),
            Cell::HistoryStatic(-1200),
        ]) {
            let resolved = resolve_cell(cell, 48000, id, 123, 0.)
                .unwrap_or_else(|e| panic!("{cell:?} failed {e:?}"));
            assert_eq!(resolved.program.id(), id);
            assert_eq!(resolved.program.digest(), resolved.recipe.program_digest);
            assert_eq!(
                resolved.program.table().samples().len() as u64,
                resolved.recipe.frames.get()
            );
            assert_eq!(
                resolved.program.segments().last().unwrap().end,
                resolved.program.table().samples().len()
            );
            if let Some(other) = &resolved.pink {
                assert_ne!(other.digest(), resolved.program.digest());
                assert_eq!(other.segments(), resolved.program.segments());
            }
            let old = resolved.program.digest();
            let frames = resolved.recipe.frames;
            let synced = resolved.with_sync(48000, 0.);
            if matches!(cell, Cell::Single(Safety | Sync)) {
                assert!(synced.is_err());
                continue;
            }
            let synced = synced.unwrap();
            let t = synced.program.table();
            assert_ne!(old, synced.program.digest());
            assert_eq!(synced.recipe.frames, frames);
            assert_eq!(synced.recipe.program_digest, t.program_digest());
            assert_eq!(t.sync_frames(), 4096);
            assert_eq!(t.samples().len(), 4096 + frames.get() as usize);
            if let Some(r) = t.right_samples() {
                assert_eq!(r[..4096], t.samples()[..4096]);
            }
            assert!(synced.with_sync(48000, 0.).is_err());
        }
        assert!(resolve_cell(Cell::Single(Cpu), 48000, id, 123, 0.).is_err());
        assert!(resolve_cell(Cell::Single(Sweep), 48000, id, 123, -60.).is_err());
    }
}

include!("measure_stimulus_duration_tests.rs");

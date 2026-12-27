//! Non-RT join. Only a callback-issued span can witness that PRE actually wrote the plan.
use super::StimulusProgram;
use crate::measure_auto_inventory::session::{CaptureProof, PointId};
use crate::{
    measure_probe_gate::ProbeRenderClock, measure_probe_stages::Trial,
    measure_probe_write::WrittenProbeSpan,
};
use std::num::NonZeroU64;

pub struct RunBinding<'a> {
    pub point: PointId,
    pub receipt: NonZeroU64,
    pub trial: Trial,
    pub recipe: NonZeroU64,
    pub program: &'a StimulusProgram,
    pub post_delay: u32,
    pub channels: u8,
}
pub struct Block<'a> {
    pub clock: ProbeRenderClock,
    pub digest: [u8; 32],
    pub trial: Trial,
    pub point: PointId,
    pub receipt: NonZeroU64,
    pub recipe: NonZeroU64,
    pub samples: &'a [f32],
}
pub struct CapturedTake<'a> {
    binding: RunBinding<'a>,
    first: ProbeRenderClock,
    frames: u32,
    samples: Box<[f32]>,
    _evidence: WrittenProbeSpan,
}
impl CapturedTake<'_> {
    pub fn samples(&self) -> &[f32] {
        &self.samples
    }
    pub fn channels(&self) -> u8 {
        self.binding.channels
    }
    /// Consume actual write evidence once, after worker analysis.
    pub fn into_proof(self) -> Option<CaptureProof> {
        Some(CaptureProof {
            point: self.binding.point,
            receipt: self.binding.receipt,
            plan: self.binding.recipe,
            first: self.first.position,
            clock: NonZeroU64::new(self.first.clock_id)?,
            epoch: NonZeroU64::new(self.first.epoch)?,
            digest: self.binding.program.digest(),
            frames: NonZeroU64::new(u64::from(self.frames))?,
        })
    }
}
pub fn seal_take<'a>(
    binding: RunBinding<'a>,
    span: WrittenProbeSpan,
    blocks: &[Block<'_>],
) -> Option<CapturedTake<'a>> {
    let p = binding.program;
    let lanes = usize::from(binding.channels);
    let (start, end) = span.range();
    let frames = u32::try_from(p.table.samples().len()).ok()?;
    if binding.point.ordinal == 0
        || binding.recipe != p.id()
        || span.trial() != binding.trial
        || !span.matches_program_digest(p.digest())
        || start.end(frames)? != end
        || !(1..=2).contains(&lanes)
        || (p.table.right_samples().is_some() && lanes != 2)
    {
        return None;
    }
    let first = ProbeRenderClock {
        position: start.position.checked_add(i64::from(binding.post_delay))?,
        ..start
    };
    let expected = first.end(frames)?;
    let mut at = first;
    let mut samples = Vec::with_capacity(frames as usize * lanes);
    for block in blocks {
        if block.clock != at
            || block.point != binding.point
            || block.receipt != binding.receipt
            || block.trial != binding.trial
            || block.digest != p.digest()
            || block.recipe != p.id()
            || block.samples.len() % lanes != 0
        {
            return None;
        }
        at.position = at.end(u32::try_from(block.samples.len() / lanes).ok()?)?;
        if at.position > expected || !block.samples.iter().all(|x| x.is_finite()) {
            return None;
        }
        samples.extend_from_slice(block.samples);
    }
    if at.position != expected {
        return None;
    }
    // Only trim a marker after verifying the entire write and return. Safety and
    // Synchronize are standalone markers and have no separate body.
    let mut first = first;
    let mut frames = frames;
    let prefix = p.table.sync_frames();
    if prefix > 0 && prefix < frames as usize {
        first.position = first.end(prefix as u32)?;
        frames -= prefix as u32;
        samples.drain(..prefix * lanes);
    }
    Some(CapturedTake {
        binding,
        first,
        frames,
        samples: samples.into_boxed_slice(),
        _evidence: span,
    })
}

// Explicit, deterministic AUTO to offline bridge. No permit is issued here.
use super::super::{Probe, ProbeTable};
use super::{compile_stimulus, Body, ProbeError, ProbePlan, ResolvedRecipe};
use crate::measure_auto_inventory::session::{Cell, Family, ResolvedRecipe as TicketRecipe};
use crate::measure_purpose_plan::{
    history::HistoryCondition,
    imd::{ImdDesignRecipe, ImdStimulus},
    peak::PeakLane,
    stereo::StereoStimulusAxis,
};
use std::num::{NonZeroU32, NonZeroU8};

#[path = "measure_stimulus_tables.rs"]
mod tables;
use tables::{pink_at_lufs, single_table};
pub struct ResolvedCell {
    pub recipe: TicketRecipe,
    pub program: StimulusProgram,
    pub pink: Option<StimulusProgram>,
}
pub use super::resolve_cell;
pub fn resolve_cell_for_layout(
    cell: Cell,
    rate_hz: u32,
    recipe_id: NonZeroU64,
    seed: u64,
    ceiling_dbfs: f64,
    mono: bool,
) -> Result<ResolvedCell, ProbeError> {
    resolve_static_layout(cell, rate_hz, recipe_id, seed, ceiling_dbfs, mono, false)
}
include!("measure_stimulus_legacy_static.rs");

fn resolve_static_layout(
    cell: Cell,
    rate_hz: u32,
    recipe_id: NonZeroU64,
    seed: u64,
    ceiling_dbfs: f64,
    mono: bool,
    legacy_static: bool,
) -> Result<ResolvedCell, ProbeError> {
    use self::Family::*;
    use self::ProbeError::*;
    let rate = rate_hz;
    if !(8000..=384000).contains(&rate) {
        return Err(InvalidRate);
    }
    let cap = super::amplitude(ceiling_dbfs)? as f32;
    let source = |probe| ProbePlan {
        rate_hz,
        seed,
        sync_peak_dbfs: None,
        probe,
    };
    let compile = |body, peak_dbfs, sync_dbfs| {
        compile_stimulus(&ResolvedRecipe {
            id: recipe_id,
            rate_hz,
            peak_dbfs,
            ceiling_dbfs,
            sync_dbfs,
            body,
        })
    };
    let src = |probe, peak| compile(Body::Source(source(probe)), peak, None);
    let mut pink = None;
    let mut hz = 0.;
    let mut channel = "L/R";
    let mut peak = -18.;
    let (waveform, program) = match cell {
        Cell::Gain(_, level)
        | Cell::HistoryGain(_, level)
        | Cell::Static(level)
        | Cell::HistoryStatic(level) => {
            peak = f64::from(level) / 100.;
            let target = match cell {
                Cell::Gain(x, _) | Cell::HistoryGain(x, _) => {
                    (20. * 2_f64.powf(f64::from(x) / 6.)).min(20000.)
                }
                _ => 1000.,
            };
            hz = target.round();
            // Fixed and added 1 kHz STATIC points share the same level rule.
            // Saved one-second steps keep their original coherent window.
            let seconds = if legacy_static {
                1
            } else {
                cell.ordinary_level_dwell_seconds()
            };
            let frames = seconds * rate;
            let probe = Probe::Sine {
                hz,
                frames,
                peak_dbfs: peak,
            };
            if matches!(cell, Cell::HistoryGain(..) | Cell::HistoryStatic(_)) {
                let make = |condition| {
                    compile(
                        Body::History {
                            probe: source(probe),
                            seed,
                            condition,
                        },
                        peak,
                        None,
                    )
                };
                pink = Some(make(HistoryCondition::SeededPink)?);
                ("history", make(HistoryCondition::Quiet)?)
            } else {
                ("sine", src(probe, peak)?)
            }
        }
        Cell::Single(Safety) => {
            // Nominal initial mark only. Further stages belong to the safety coordinator.
            peak = -60.;
            if peak > ceiling_dbfs {
                return Err(InvalidLevel);
            }
            (
                "pilot",
                single_table(recipe_id, ProbeTable::safety_mark_offline(rate, -6000)?),
            )
        }
        Cell::Single(Sync) => {
            peak = -60.;
            ("chirp", compile(Body::Synchronize, peak, Some(peak))?)
        }
        Cell::Single(Sweep | HarmonicSweep) => {
            ("sweep", src(Probe::Sweep { peak_dbfs: peak }, peak)?)
        }
        Cell::Single(Pink) => (
            "pink",
            src(
                Probe::Pink {
                    frames: rate * 4,
                    peak_dbfs: peak,
                },
                peak,
            )?,
        ),
        Cell::Single(AttackRelease) => {
            hz = 1000.;
            peak = -6.;
            (
                "dynamics",
                compile(
                    Body::Dynamics {
                        carrier: 1000,
                        levels: [-30., -6.],
                        repeats: NonZeroU8::new(3).unwrap(),
                    },
                    peak,
                    None,
                )?,
            )
        }
        Cell::Single(Burst) => {
            hz = 1000.;
            peak = -12.;
            let quiet = NonZeroU32::new(rate / 10).ok_or(InvalidFrames)?;
            (
                "burst",
                compile(
                    Body::Burst {
                        before: quiet,
                        after: quiet,
                    },
                    peak,
                    None,
                )?,
            )
        }
        Cell::Single(Harmonics18 | Harmonics6 | Thdn | Hardware) => {
            let frames = if cell == Cell::Single(Hardware) {
                rate
            } else {
                crate::measure_offline::harmonic_temporal::harmonic_capture_frames(rate)
            };
            hz = (1000. * f64::from(frames) / f64::from(rate)).round() * f64::from(rate)
                / f64::from(frames);
            if cell == Cell::Single(Harmonics6) {
                peak = -6.;
            }
            (
                "sine",
                src(
                    Probe::Sine {
                        hz,
                        frames,
                        peak_dbfs: peak,
                    },
                    peak,
                )?,
            )
        }
        Cell::Single(Smpte | TwinTone) => {
            let kind = if cell == Cell::Single(Smpte) {
                hz = 7000.;
                ImdDesignRecipe::LowHighSidebands
            } else {
                hz = 20000.;
                ImdDesignRecipe::ClosePairDifference
            };
            (
                "imd",
                compile(
                    Body::Intermodulation {
                        kind,
                        frames: rate,
                        control: ImdStimulus::BothCarriers,
                    },
                    peak,
                    None,
                )?,
            )
        }
        Cell::Single(Left | Right | Mid | Side) => {
            use StereoStimulusAxis as Axis;
            let (label, axis) = match cell {
                Cell::Single(Left) => ("L", Axis::Left),
                Cell::Single(Right) => ("R", Axis::Right),
                Cell::Single(Mid) => ("M", Axis::Mid),
                _ => ("S", Axis::Side),
            };
            channel = label;
            ("sweep", compile(Body::Stereo(axis), peak, None)?)
        }
        Cell::Single(TruePeak) => {
            peak = 0.;
            hz = f64::from(rate) / 4.;
            channel = if mono { "MONO" } else { "L" };
            let body = match mono {
                true => Body::MonoPeak(10),
                false => Body::Peak(PeakLane::Left, 10),
            };
            ("fs/4", compile(body, peak, None)?)
        }
        Cell::Single(Loudness) => {
            let t = pink_at_lufs(rate, seed, ceiling_dbfs)?;
            peak = 20.
                * f64::from(t.samples().iter().copied().map(f32::abs).fold(0., f32::max)).log10();
            ("pink -20 LUFS", single_table(recipe_id, t))
        }
        Cell::Single(Step | NoiseFloor | TruePeakPair) => {
            let mut data = vec![0f32; rate as usize];
            let mut ranges: Vec<_> = std::iter::once(0..data.len()).collect();
            let name = match cell {
                Cell::Single(Step) => {
                    peak = -12.;
                    let mid = data.len() / 2;
                    data[mid..].fill(super::amplitude(peak)? as f32);
                    ranges = vec![0..mid, mid..data.len()];
                    "step"
                }
                Cell::Single(TruePeakPair) => {
                    peak = -6.;
                    hz = f64::from(rate) / 4.;
                    for (i, x) in data.iter_mut().enumerate() {
                        let t = std::f64::consts::TAU * i as f64 / f64::from(rate);
                        *x = (((hz - 1.) * t).sin() + ((hz + 1.) * t).sin()) as f32;
                    }
                    super::set_peak(&mut data, peak)?;
                    "fs/4 ± 1 Hz"
                }
                _ => {
                    peak = -120.;
                    "silence"
                }
            };
            if data.iter().any(|v| v.abs() > cap) {
                return Err(InvalidLevel);
            }
            let mut p = single_table(
                recipe_id,
                ProbeTable {
                    samples: data.into_boxed_slice(),
                    right: None,
                    sync_frames: 0,
                    rate_hz,
                },
            );
            p.parts = ranges.into_boxed_slice();
            (name, p)
        }
        Cell::Single(Alias) => {
            // Resolve a finite ordered sweep of coherent observation windows. Reject
            // unresolved bins instead of silently substituting a closer harmonic.
            let frames = super::fold_margin::FFT_FRAMES as u32;
            // Below this bin no order up to 64 reaches past Nyquist, so nothing folds.
            let folding = frames / (2 * 64) + 1;
            let first = ((1000. * f64::from(frames) / f64::from(rate)).ceil() as u32).max(folding);
            let last = frames * 45 / 100;
            let mut data = Vec::new();
            let mut ranges = Vec::new();
            for i in 0..super::fold_margin::DWELLS as u32 {
                let target = first + (last - first) * i / (super::fold_margin::DWELLS as u32 - 1);
                let part = (0..8)
                    .filter_map(|offset| target.checked_sub(offset))
                    .chain(target + 1..target + 8)
                    .find_map(|bin| {
                        super::FoldStimulusPlan::prepare(rate, frames, bin, 64, peak, ceiling_dbfs)
                            .ok()
                    })
                    .ok_or(InvalidFrequency)?;
                let segment = part.render_offline().map_err(|_| InvalidFrames)?;
                let start = data.len();
                super::fold_margin::append_period(&mut data, segment.samples(), rate)
                    .ok_or(InvalidFrames)?;
                ranges.push(start..data.len());
            }
            if data.len() > super::max_body_frames(rate) as usize {
                return Err(InvalidFrames);
            }
            let mut p = single_table(
                recipe_id,
                ProbeTable {
                    samples: data.into_boxed_slice(),
                    right: None,
                    sync_frames: 0,
                    rate_hz,
                },
            );
            p.parts = ranges.into_boxed_slice();
            ("alias/16-margin", p)
        }
        Cell::Single(family @ (LowHarmonics | LowModulation | LowStep)) => {
            let w = super::low::build(family, rate).ok_or(InvalidFrequency)?;
            (hz, peak) = (w.hz, w.peak_dbfs);
            if w.samples.iter().any(|v| v.abs() > cap) {
                return Err(InvalidLevel);
            }
            let table = ProbeTable {
                samples: w.samples.into_boxed_slice(),
                right: None,
                sync_frames: 0,
                rate_hz,
            };
            let mut p = single_table(recipe_id, table);
            p.parts = w.parts.into_boxed_slice();
            (w.name, p)
        }
        // CPU uses passive timing, never synthesize a signal to stand in for scheduling evidence.
        Cell::Single(Cpu) => return Err(InvalidFrames),
    };
    let frames = NonZeroU64::new(program.table().samples().len() as u64).ok_or(InvalidFrames)?;
    let definition = serde_json::to_vec(&(
        "hypha.cell.v1",
        cell,
        rate,
        seed,
        ceiling_dbfs,
        channel,
        waveform,
        hz,
        peak,
        program.segments(),
    ))
    .map_err(|_| InvalidFrames)?;
    let recipe = TicketRecipe {
        cell,
        plan: recipe_id,
        seed,
        channel: channel.into(),
        captured_channels: if mono { 1 } else { 2 },
        waveform: waveform.into(),
        frames,
        actual_hz: hz,
        level_cdbfs: (peak * 100.).round() as i16,
        program_digest: program.digest(),
        pink_history_digest: pink.as_ref().map(StimulusProgram::digest),
        definition: definition.into_boxed_slice(),
    };
    Ok(ResolvedCell {
        recipe,
        program,
        pink,
    })
}

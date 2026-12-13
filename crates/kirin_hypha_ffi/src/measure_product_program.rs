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
}
impl Descriptor {
    pub(super) fn resolve(&self, p: &Prepared, limit: i16) -> Option<FixedProgram> {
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
                if frames < quantum * 4 || frames % quantum != 0 {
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
#[derive(Default)]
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
}

fn read_result(owner: &KirinSignalTrialOwner) -> Option<ResultPoint> {
    let p = owner.product.as_ref()?;
    if owner.control.stopped {
        return None;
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
        Reading::Grid(g) if out.count == 3 => {
            out.hz = g.hz;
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
    let Some(p) = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        read_result(unsafe { owner.as_ref() }?)
    }))
    .ok()
    .flatten() else {
        return 0;
    };
    unsafe { point.write(p) };
    1
}

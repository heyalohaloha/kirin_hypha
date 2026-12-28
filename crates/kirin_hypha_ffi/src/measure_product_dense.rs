//! Separate ABI for live dense sweep display. Never saved into a ResultPoint.
use super::program::ResultPoint;
use kirin_measure::measure_probe_response::{
    log_sweep::dense::{apply_pink, DensePoint, DENSE_COUNT},
    pink::PinkResponse,
};

#[derive(Clone)]
pub(super) struct PendingDense {
    run: u64,
    session: u64,
    generation: u64,
    ordinal: u32,
    sweep_receipt: u64,
    sweep_plan: u64,
    lag: f64,
    rate: u32,
    points: Vec<DensePoint>,
}
impl PendingDense {
    pub(super) fn new(report: &ResultPoint, lag: f64, rate: u32, points: Vec<DensePoint>) -> Self {
        Self {
            run: report.run,
            session: report.session,
            generation: report.generation,
            ordinal: report.ordinal,
            sweep_receipt: report.receipt,
            sweep_plan: report.plan,
            lag,
            rate,
            points,
        }
    }
    pub(super) fn qualify(
        mut self,
        pink_report: &ResultPoint,
        pink: &PinkResponse,
    ) -> Option<Box<DenseRead>> {
        if pink_report.kind != 13
            || self.run != pink_report.run
            || self.session != pink_report.session
            || self.generation != pink_report.generation
            || self.ordinal.checked_add(1) != Some(pink_report.ordinal)
            || self.sweep_receipt == pink_report.receipt
            || self.sweep_plan == pink_report.plan
            || self.points.len() != DENSE_COUNT
        {
            return None;
        }
        apply_pink(&mut self.points, pink);
        let mut out = Box::new(DenseRead {
            version: 1,
            bytes: std::mem::size_of::<DenseRead>() as u32,
            count: DENSE_COUNT as u32,
            rate: self.rate,
            run: self.run,
            session: self.session,
            generation: self.generation,
            sweep_plan: self.sweep_plan,
            sweep_receipt: self.sweep_receipt,
            pink_plan: pink_report.plan,
            pink_receipt: pink_report.receipt,
            rows: [DenseWirePoint::default(); DENSE_COUNT],
        });
        for (w, p) in out.rows.iter_mut().zip(self.points) {
            w.nominal_hz = p.nominal_hz;
            w.lo_hz = p.lo_hz;
            w.hi_hz = p.hi_hz;
            if p.tail_cut {
                w.flags = 3;
                continue;
            }
            if let (Some(hz), Some(db), Some(a), Some(delay), Some(coherence)) = (
                p.observed_hz,
                p.gain_db,
                p.phase_aligned,
                p.delay_seconds,
                p.coherence,
            ) {
                let raw = a - std::f64::consts::TAU * hz * self.lag / f64::from(self.rate);
                if raw.is_finite() {
                    w.flags = if p.low_resolution { 2 } else { 1 };
                    w.count = p.count;
                    w.observed_hz = hz;
                    w.gain_db = db;
                    w.aligned_phase = a;
                    w.raw_phase = raw;
                    w.delay_seconds = delay;
                    w.coherence = coherence;
                }
            }
        }
        Some(out)
    }
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct DenseWirePoint {
    flags: u32,
    count: u32,
    nominal_hz: f64,
    lo_hz: f64,
    hi_hz: f64,
    observed_hz: f64,
    gain_db: f64,
    aligned_phase: f64,
    raw_phase: f64,
    delay_seconds: f64,
    coherence: f64,
}
#[repr(C)]
#[derive(Clone)]
pub struct DenseRead {
    version: u32,
    bytes: u32,
    count: u32,
    rate: u32,
    run: u64,
    session: u64,
    generation: u64,
    sweep_plan: u64,
    sweep_receipt: u64,
    pink_plan: u64,
    pink_receipt: u64,
    rows: [DenseWirePoint; DENSE_COUNT],
}
impl DenseRead {
    pub(super) fn matches(&self, report: &ResultPoint) -> bool {
        report.kind == 13
            && report.run == self.run
            && report.session == self.session
            && report.generation == self.generation
            && report.plan == self.pink_plan
            && report.receipt == self.pink_receipt
    }
}

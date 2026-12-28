//! The sweep's added frequencies, beside the 31 rows of a ResultPoint and with
//! their own reader: the ResultPoint layout and its rows stay as they are.
//! A sweep report has sweep rows (0 flags, 1 Hz, 3 phase, 4 group delay ms,
//! 7 gain dB, 8 raw phase); the pink report that follows has its coherence at
//! the same frequencies (0 flags, 1 Hz, 2 coherence). A point that fails a
//! check has no value.
use super::program::ResultPoint;
use super::spectral::{agreed, raw_phase};
use kirin_measure::measure_probe_response::{
    log_sweep::{
        added::{bins, AddedRead as Take1, ADDED_COUNT},
        FREQ,
    },
    pink::PinkResponse,
    repeated_gain, RepeatedGain,
};
use kirin_measure::measure_probe_signal::RESPONSE_FRAMES;

#[repr(C)]
#[derive(Clone, Debug)]
pub struct AddedRead {
    version: u32,
    bytes: u32,
    count: u32,
    rate: u32,
    run: u64,
    session: u64,
    generation: u64,
    plan: u64,
    receipt: u64,
    rows: [[f64; 11]; ADDED_COUNT],
}
impl AddedRead {
    /// None where the takes carry no added frequencies (a rate without them).
    pub(super) fn new(
        report: &ResultPoint,
        takes: [&[Take1]; 3],
        lag: f64,
        rate: u32,
    ) -> Option<Box<Self>> {
        rows(takes, lag, rate).map(|rows| Self::of(report, rate, rows))
    }
    pub(super) fn pink(report: &ResultPoint, pink: &PinkResponse, rate: u32) -> Option<Box<Self>> {
        coherence_rows(pink, rate).map(|rows| Self::of(report, rate, rows))
    }
    fn of(report: &ResultPoint, rate: u32, rows: [[f64; 11]; ADDED_COUNT]) -> Box<Self> {
        Box::new(Self {
            version: 1,
            bytes: std::mem::size_of::<Self>() as u32,
            count: ADDED_COUNT as u32,
            rate,
            run: report.run,
            session: report.session,
            generation: report.generation,
            plan: report.plan,
            receipt: report.receipt,
            rows,
        })
    }
    pub(super) fn matches(&self, report: &ResultPoint) -> bool {
        (report.kind == 23 || report.kind == 13)
            && report.run == self.run
            && report.session == self.session
            && report.generation == self.generation
            && report.plan == self.plan
            && report.receipt == self.receipt
    }
}

/// The lowest coherence from the one of the 31 below up to the added point,
/// read like a pink row of the 31. No value where a bin of that span was not
/// observed, which includes everything above the pink range.
pub(super) fn coherence_rows(pink: &PinkResponse, rate: u32) -> Option<[[f64; 11]; ADDED_COUNT]> {
    let df = f64::from(rate) / f64::from(RESPONSE_FRAMES);
    let mut out = [[0.; 11]; ADDED_COUNT];
    for (row, k) in out.iter_mut().zip(bins(rate)?) {
        let hz = k as f64 * df;
        row[0] = 1.;
        row[1] = hz;
        let start = FREQ
            .iter()
            .rfind(|&&f| f < hz)
            .map_or(20, |f| f.ceil() as u32);
        let end = hz.ceil() as u32;
        let span = pink
            .bins
            .iter()
            .filter(|b| b.hz >= start && b.hz <= end)
            .try_fold((1.0_f64, 0u32), |(v, n), b| {
                Some((v.min(b.coherence?), n + 1))
            });
        if let Some((lowest, n)) = span {
            if n == end - start + 1 {
                row[2] = lowest;
                row[0] += 16.;
            }
        }
    }
    Some(out)
}

pub(super) fn rows(takes: [&[Take1]; 3], lag: f64, rate: u32) -> Option<[[f64; 11]; ADDED_COUNT]> {
    if takes.iter().any(|t| t.len() != ADDED_COUNT) {
        return None;
    }
    let mut out = [[0.; 11]; ADDED_COUNT];
    for (i, row) in out.iter_mut().enumerate() {
        let v = takes.map(|t| t[i]);
        if v[1].hz != v[0].hz || v[2].hz != v[0].hz {
            return None;
        }
        row[0] = 1.;
        row[1] = v[0].hz;
        if v.iter().any(|t| t.tail_cut) {
            row[0] += 64.;
            continue;
        }
        if !v.iter().all(|t| t.resolved) {
            continue;
        }
        let RepeatedGain::Measured { gain_db, .. } = repeated_gain(v.map(|t| t.gain_db)) else {
            continue;
        };
        let phase = v.map(|t| Some((t.phase_radians?, 1000. * t.group_delay_seconds?)));
        let [Some(a), Some(b), Some(c)] = phase else {
            continue;
        };
        let Some((angle, group_ms)) = agreed([a, b, c], rate) else {
            continue;
        };
        row[0] += 2.;
        row[3] = angle;
        match group_ms {
            Some(ms) => row[4] = ms,
            None => row[0] += 128.,
        }
        row[7] = gain_db;
        row[8] = raw_phase(angle, v[0].hz, lag, rate);
    }
    Some(out)
}

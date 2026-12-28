//! The six frequencies added to the 31 of the sweep's response. They are read
//! from the same record with the same checks, and carried beside the 31 points:
//! nothing here changes a bin or a reading of those.
use super::{dense, sweep_window::LinearRecord, tail_witness, Complex, ResponseBin, FREQ};
use crate::measure_probe_response::RESPONSE_FRAMES;

pub const ADDED_COUNT: usize = 6;

/// Nominal frequencies per host rate. All lie inside what the sweep reads
/// (0.96 of 0.45 of the rate). A rate that is not listed has none.
pub fn frequencies(rate: u32) -> Option<[f64; ADDED_COUNT]> {
    Some(match rate {
        44_100 => [12000., 14500., 15000., 17500., 18000., 19000.],
        48_000 => [13000., 16500., 17500., 18500., 19000., 20700.],
        88_200 => [22400., 25000., 28000., 33000., 36500., 38000.],
        96_000 => [22400., 28000., 31500., 35500., 37500., 41400.],
        176_400 => [28000., 40000., 50000., 63000., 71000., 76000.],
        192_000 => [31500., 40000., 50000., 63000., 71000., 80000.],
        _ => return None,
    })
}

/// The transform bins the added frequencies are read at.
pub fn bins(rate: u32) -> Option<[usize; ADDED_COUNT]> {
    let df = f64::from(rate) / f64::from(RESPONSE_FRAMES);
    frequencies(rate).map(|f| f.map(|hz| (hz / df).round() as usize))
}

/// One added frequency of one take. `hz` is the bin that was read.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct AddedRead {
    pub hz: f64,
    pub gain_db: Option<f64>,
    /// Radians, unwrapped along the grid like the bins of the 31 points.
    pub phase_radians: Option<f64>,
    pub group_delay_seconds: Option<f64>,
    /// The shorter windows agree here and at the two of the 31 around it.
    pub resolved: bool,
    /// The take ended before this frequency settled.
    pub tail_cut: bool,
}

/// Energy beyond the observed tail at the added bins, judged like the 31.
pub(super) fn witness(seen: &[Complex<f64>], mask: &[bool], fs: f64) -> Vec<Option<bool>> {
    let df = fs / f64::from(RESPONSE_FRAMES);
    bins(fs as u32).map_or_else(Vec::new, |bins| {
        tail_witness::flags_high(seen, mask, fs, &bins.map(|k| k as f64 * df))
    })
}

/// Read after the grid filled `bins` and before the 31 points' tail cuts
/// clear any of them.
pub(super) fn read(
    record: &LinearRecord,
    bins_read: &[ResponseBin],
    fs: f64,
    limit: f64,
    tail: &[Option<bool>],
    legacy_cut: &[bool; 31],
) -> Vec<AddedRead> {
    let Some(indexes) = bins(fs as u32) else {
        return Vec::new();
    };
    let df = fs / f64::from(RESPONSE_FRAMES);
    let native = |hz: f64| (hz / df).round() * df;
    let windows = record.apertures();
    indexes
        .into_iter()
        .enumerate()
        .map(|(i, k)| {
            let hz = k as f64 * df;
            let below = FREQ.iter().rposition(|&f| native(f) < hz);
            let above = FREQ.iter().position(|&f| native(f) > hz);
            // A neighbour above the band was never observed, so it cannot say
            // that the take ended early.
            let neighbour_cut = [below, above]
                .into_iter()
                .flatten()
                .any(|j| legacy_cut[j] && native(FREQ[j]) <= dense::top_hz(limit));
            let tail_cut = tail.get(i) != Some(&Some(false)) || neighbour_cut;
            let around = [below, above].map(|j| j.map_or(hz, |j| native(FREQ[j])));
            let resolved = !tail_cut
                && windows
                    .as_ref()
                    .and_then(|w| record.resolved(w, hz, around))
                    == Some(true);
            let mut out = AddedRead {
                hz,
                resolved,
                tail_cut,
                ..Default::default()
            };
            if let Some(b) = bins_read.get(k).filter(|_| !tail_cut) {
                out.gain_db = b.gain_db;
                out.phase_radians = b.phase_radians;
                out.group_delay_seconds = b.group_delay_seconds;
            }
            out
        })
        .collect()
}

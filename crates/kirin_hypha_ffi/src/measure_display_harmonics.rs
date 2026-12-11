//! Fixed SIGNAL harmonic readout from the exact accepted result.
//! No FFT on the message thread, no guessed fundamental or order.
use kirin_measure::{
    measure_export::{Basis, MeasureDocument, SignalKind, Source},
    measure_presentation::MeasureState,
};

pub(super) const HARMONIC_ORDERS: usize = 8;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct KirinMeasureHarmonicSeries {
    // H2..H9; missing is represented by its cleared bit, never 0 dBc.
    pub(super) measured_mask: u32,
    pub(super) dbc: [f64; HARMONIC_ORDERS],
}

pub(super) fn measured_harmonics(
    document: &MeasureDocument,
) -> Option<(Basis, KirinMeasureHarmonicSeries)> {
    if document.source != Source::Signal
        || document.plan.signal != Some(SignalKind::Sine)
        || document.plan.levels_dbfs.len() != 1
    {
        return None;
    }
    let [fundamental] = document.plan.frequencies_hz.as_slice() else {
        return None;
    };
    if !fundamental.is_finite() || *fundamental <= 0.0 {
        return None;
    }
    let mut rows = document.results.iter().filter(|row| row.id == "harmonics");
    let row = rows.next()?;
    if rows.next().is_some() || row.unit != "dBc" {
        return None;
    }

    let mut bands = KirinMeasureHarmonicSeries::default();
    let nyquist = f64::from(document.sample_rate_hz) * 0.5;
    // Validated documents carry the exact frequency of each measured point;
    // only tolerate arithmetic roundoff, not adjacent or snapped FFT bins.
    let mut seen = 0_u32;
    for point in &row.curve {
        let target = (0..HARMONIC_ORDERS).find(|&index| {
            let hz = *fundamental * (index as f64 + 2.0);
            hz < nyquist && (point.frequency_hz - hz).abs() <= 8.0 * f64::EPSILON * hz
        });
        let Some(index) = target else { continue };
        let bit = 1_u32 << index;
        if seen & bit != 0 {
            return None; // Ambiguous order: never choose one point arbitrarily.
        }
        seen |= bit;
        if point.state != MeasureState::Measured {
            continue;
        }
        let Some(dbc) = point.value.filter(|n| n.is_finite()) else {
            return None;
        };
        bands.measured_mask |= bit;
        bands.dbc[index] = dbc;
    }
    (bands.measured_mask != 0).then_some((row.basis, bands))
}

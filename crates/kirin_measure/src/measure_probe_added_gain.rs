//! The saved gain of the frequencies added beside the 31 points.
use super::*;

/// The same three-take rule as the sweep's other gain points. Empty where the
/// rate has no added frequencies.
pub fn present_qualified_added_gain(
    ticket: MeasureTicket,
    runs: [&QualifiedSweepObservation; 3],
    comparison_epoch: NonZeroU64,
) -> Result<Vec<PlotPoint>, ResponseError> {
    if !same_sweep_repeats(ticket, runs) {
        return Err(ResponseError::Invalid);
    }
    let [a, b, c] = runs;
    if a.added.len() != b.added.len() || a.added.len() != c.added.len() {
        return Err(ResponseError::Invalid);
    }
    let mut plot = Vec::with_capacity(a.added.len());
    for (i, point) in a.added.iter().enumerate() {
        if b.added[i].hz != point.hz || c.added[i].hz != point.hz {
            return Err(ResponseError::Invalid);
        }
        let scope = RepeatPointScope {
            comparison_epoch: comparison_epoch.get(),
            sample_rate_hz: a.rate,
            frequency_hz: point.hz,
            unit: RepeatUnit::AmplitudeDb,
        };
        let takes = runs.map(|run| RepeatObservation {
            scope,
            capture_epoch: run.capture_id.get(),
            value: run.added[i].gain_db,
        });
        plot.push(prepare_repeat_point(takes).map_err(|_| ResponseError::Invalid)?);
    }
    Ok(plot)
}

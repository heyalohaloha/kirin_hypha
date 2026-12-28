// One HISTORY row: what the takes say the earlier signal did to the gain.
fn history_row(
    out: &mut ResultPoint,
    verdict: &kirin_measure::measure_offline::history::HistoryVerdict,
    after_loud: bool,
    takes: &[GridGainTake],
) -> Option<()> {
    use kirin_measure::measure_offline::history::HistoryVerdict;
    out.kind = 15;
    out.qualifier = if after_loud { 4 } else { 0 };
    match verdict {
        HistoryVerdict::Unknown => out.qualifier |= 8,
        HistoryVerdict::Stable { .. } => {
            if let Some(q) = takes.get(..3) {
                out.low = q.iter().map(|t| t.gain_db).fold(f64::INFINITY, f64::min);
                out.high = q
                    .iter()
                    .map(|t| t.gain_db)
                    .fold(f64::NEG_INFINITY, f64::max);
            } else {
                out.qualifier |= 8;
            }
        }
        HistoryVerdict::History {
            loud_minus_quiet_db,
            ..
        } => {
            if !loud_minus_quiet_db.is_finite() {
                return None;
            }
            out.qualifier |= 1;
            out.value = *loud_minus_quiet_db;
        }
        HistoryVerdict::Varying { .. } => out.qualifier |= 2,
    }
    Some(())
}

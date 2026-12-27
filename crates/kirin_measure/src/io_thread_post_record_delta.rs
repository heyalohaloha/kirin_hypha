//! Last exact LEVEL delta observed during one Record, independent of current/HOLD presentation.
use crate::delta::DeltaResult;
use crate::meter_delta_history::TimeComparisonReason;
use crate::meter_session::TimeSourceSpan;
use crate::record::delta_boundary::RecordDeltaBoundary;
use crate::{MeterDeltaHistoryExchange, MeterHistoryResolution};

#[derive(Default)]
pub(super) struct RecordDeltaCache {
    generation: Option<u64>,
    span: Option<TimeSourceSpan>,
    pre_span: Option<TimeSourceSpan>,
    pre_requalifying: bool,
    exact: Option<([Option<f64>; 4], Option<f64>)>,
}

impl RecordDeltaCache {
    pub(super) fn resolve(
        &mut self,
        generation: u64,
        legacy: DeltaResult,
        history: Option<&MeterDeltaHistoryExchange>,
        boundary: Option<RecordDeltaBoundary>,
    ) -> DeltaResult {
        let view = history.and_then(|history| {
            history
                .time_comparison(MeterHistoryResolution::Hz10, 0, u64::MAX, 0)?
                .ok()
                .flatten()
        });
        let point = view
            .as_ref()
            .filter(|view| view.reason == TimeComparisonReason::Active)
            .and_then(|view| view.point.as_ref());
        let pre_span = view
            .as_ref()
            .map(|view| view.pre_span)
            .filter(|span| span.valid());
        self.select_with_pre_span(generation, legacy, point, boundary, pre_span)
    }

    #[cfg(test)]
    fn select(
        &mut self,
        generation: u64,
        legacy: DeltaResult,
        point: Option<&crate::meter_session::time_observation::TimeRawPoint>,
        boundary: Option<RecordDeltaBoundary>,
    ) -> DeltaResult {
        self.select_with_pre_span(generation, legacy, point, boundary, None)
    }

    fn select_with_pre_span(
        &mut self,
        generation: u64,
        mut legacy: DeltaResult,
        point: Option<&crate::meter_session::time_observation::TimeRawPoint>,
        boundary: Option<RecordDeltaBoundary>,
        pre_span: Option<TimeSourceSpan>,
    ) -> DeltaResult {
        if self.generation != Some(generation) {
            self.generation = Some(generation);
            self.span = None;
            self.pre_span = None;
            self.pre_requalifying = false;
            self.exact = None;
        }
        // Keep the last exact point only within this admitted measurement span.
        // A busy boundary read is not evidence of a reset.
        if let Some(boundary) = boundary {
            if self.span != Some(boundary.span) {
                self.span = Some(boundary.span);
                self.exact = None;
            }
        }
        // A comparison snapshot can prove a new PRE span before a new exact pair.
        // Its default span (or a busy read with no snapshot) proves nothing.
        if let Some(pre_span) = pre_span {
            if self.pre_span != Some(pre_span) {
                self.pre_requalifying = self.pre_span.is_some();
                self.pre_span = Some(pre_span);
                self.exact = None;
            }
        }
        if let Some(point) =
            point.filter(|point| boundary.is_some_and(|boundary| boundary.admits(point)))
        {
            self.exact = Some((point.wire.values[..4].try_into().unwrap(), point.wire.crest));
            self.pre_requalifying = false;
        }
        if let Some(([m, s, tp, psr], crest)) = self.exact {
            legacy.lufs = m;
            legacy.lufs_s = s;
            legacy.tp = tp;
            legacy.psr = psr;
            legacy.crest = crest;
            // RecordDisplay materializes this snapshot when the legacy PRE file becomes stale.
            if let Some(snapshot) = legacy.last_active.as_mut() {
                snapshot.lufs = m;
                snapshot.lufs_s = s;
                snapshot.tp = tp;
                snapshot.psr = psr;
                snapshot.crest = crest;
            }
        } else if self.pre_requalifying {
            // A still-Active legacy file does not prove an exact point in
            // this newly admitted PRE span. Unrelated observations stay intact.
            legacy.lufs = None;
            legacy.lufs_s = None;
            legacy.tp = None;
            legacy.psr = None;
            legacy.crest = None;
            if let Some(snapshot) = legacy.last_active.as_mut() {
                snapshot.lufs = None;
                snapshot.lufs_s = None;
                snapshot.tp = None;
                snapshot.psr = None;
                snapshot.crest = None;
            }
        }
        legacy
    }
}

#[cfg(test)]
#[path = "io_thread_post_record_delta_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "io_thread_post_record_boundary_tests.rs"]
mod boundary_tests;

#[cfg(test)]
#[path = "io_thread_post_record_reset_tests.rs"]
mod reset_tests;

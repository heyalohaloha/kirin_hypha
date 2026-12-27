//! One item that cannot be read never ends the list. Every safety check of its
//! takes has passed by then: route, pair, clock, press, level and path. Only
//! the reading is missing, so the item is recorded as unavailable.
use super::*;
use crate::measure_display_ffi::recipes::auto_result_curves::Preview;
use kirin_measure::measure_auto_inventory::session::bundle::file::Metric;

/// `ResultPoint::kind` of an item that was sent and could not be read.
const UNREAD: u32 = 48;

pub(in super::super) struct Accepted {
    pub report: ResultPoint,
    pub lags: Vec<f64>,
    pub alignment: Option<f64>,
    pub auto_low: Vec<Metric>,
    pub preview: Preview,
    pub limited_floor: bool,
}

/// The card this family is shown on.
const fn card(cell: Cell) -> u32 {
    match cell {
        Cell::Single(family) => match family {
            Family::Safety | Family::Sync | Family::Hardware | Family::Cpu => 0,
            Family::Sweep | Family::Pink => 1,
            Family::AttackRelease | Family::Step | Family::Burst | Family::LowStep => 2,
            Family::Left | Family::Right | Family::Mid | Family::Side => 4,
            Family::Loudness | Family::TruePeak | Family::TruePeakPair => 5,
            _ => 3,
        },
        Cell::Static(..) => 2,
        _ => 1,
    }
}

impl Journey {
    /// `metrics` is None when the takes themselves could not be analysed.
    pub(in super::super) fn accept_or_skip(
        &mut self,
        p: &ProductCapture,
        metrics: Option<ObservedMetrics>,
        takes: usize,
    ) -> Option<Accepted> {
        let read = metrics.and_then(|mut m| {
            let mut attempt = self.clone();
            let auto_low = std::mem::take(&mut m.auto_low);
            let preview = std::mem::replace(&mut m.auto_preview, Preview::Empty);
            let limited_floor = m.limited_floor;
            let lags = m.receipts.iter().map(|t| t.lag_samples).collect();
            let alignment = super::super::handoff::sweep_alignment(&m);
            let report = attempt.accept(p, m);
            if report.is_some() {
                std::mem::swap(self, &mut attempt);
            }
            attempt.parked = true; // a spare copy: letting it go never ends the list
            let report = report?;
            Some(Accepted {
                report,
                lags,
                alignment,
                auto_low,
                preview,
                limited_floor,
            })
        });
        read.or_else(|| {
            self.ready_dense = None;
            self.ready_added = None;
            self.pending_dense = None;
            Some(Accepted {
                report: self.skip(p, takes)?,
                lags: Vec::new(),
                alignment: None,
                auto_low: Vec::new(),
                preview: Preview::Empty,
                limited_floor: false,
            })
        })
    }

    fn skip(&mut self, p: &ProductCapture, takes: usize) -> Option<ResultPoint> {
        if !self.matches(p) {
            return None;
        }
        let ticket = self.pending.take()?;
        let r = &ticket.recipe;
        if r.plan.get() != p.spec.pair.plan {
            return None;
        }
        self.missing = self.missing.checked_add(1)?;
        let report = ResultPoint {
            digest: r.program_digest,
            run: p.spec.pair.run,
            plan: p.spec.pair.plan,
            receipt: p.spec.pair.take,
            generation: p.spec.pair.generation,
            session: ticket.point.run.get(),
            ordinal: ticket.point.ordinal,
            seed: r.seed,
            frames: r.frames.get(),
            hz: r.actual_hz,
            peak: f64::from(r.level_cdbfs) / 100.,
            count: u32::try_from(takes).ok()?,
            kind: UNREAD,
            qualifier: card(r.cell),
            missing: self.missing,
            ..Default::default()
        };
        matches!(
            self.session.unavailable(&ticket, "NOT MEASURED".into()),
            Advance::More | Advance::Complete
        )
        .then_some(report)
    }
}

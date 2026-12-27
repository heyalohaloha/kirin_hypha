//! Optional same-report visual evidence under the existing file budget.
use super::{encode, Curve, Export, Journal, Part, Receipt, Snapshot};
impl Journal {
    pub(super) fn append_derived(&mut self, r: &Receipt, mut next: Vec<Curve>) {
        // Optional presentation can never reject the normal accepted result.
        // The append uses the exact report receipt and existing curve ownership.
        let candidate = next.iter().chain(&self.derived).collect::<Vec<_>>();
        if !next.is_empty()
            && candidate.len() <= 17
            && next.iter().all(|c| {
                c.ordinal == r.ordinal
                    && c.plan_id == r.plan_id
                    && c.trial == r.last_take
                    && self.owns_curve(c.ordinal, c.plan_id, c.trial)
                    && matches!(
                        (r.kind, c.reference.as_str(), c.band.as_str(), c.axis),
                        (27, "PRE / POST", "WAVESHAPING 1 kHz", "sample")
                            | (23, "POST", "WATERFALL" | "DIRECT SOUND", "Hz")
                    )
                    && !c.bins.is_empty()
                    && c.bins.len() <= (if r.kind == 27 { 256 } else { 30 })
                    && c.row.is_none_or(f64::is_finite)
                    && c.bins.iter().all(|b| b.proof_consistent())
            })
            && serde_json::to_vec(&candidate).is_ok_and(|v| v.len() <= 96_000)
        {
            self.derived.append(&mut next);
        }
    }
}

impl Part {
    pub fn with_result_curves(mut self, curves: Vec<Curve>) -> Self {
        self.derived = curves;
        self
    }
}

impl Journal {
    pub(super) fn encode_derived<'a>(
        &self,
        common: impl Fn() -> Snapshot<'a>,
        name: &str,
        when: u64,
        curves: &[Curve],
        added: &[Curve],
    ) -> Option<Export> {
        let added = added.iter().collect::<Vec<_>>();
        let all = curves.iter().chain(&self.derived).collect::<Vec<_>>();
        let continued = self.relabelled();
        let reports = continued.as_ref().map_or(&self.reports, |c| &c.reports);
        let write = |lines: &[&Curve]| match &continued {
            Some(c) => encode(c.over(common()), name, when, reports, lines, &added),
            None => encode(common(), name, when, reports, lines, &added),
        };
        if all.len() > 16384 {
            return write(&all[..curves.len()]);
        }
        write(&all).or_else(|| {
            (!self.derived.is_empty())
                .then(|| write(&all[..curves.len()]))
                .flatten()
        })
    }
}

#[cfg(test)]
#[path = "measure_auto_derived_curves_tests.rs"]
mod tests;

impl super::Journal {
    /// Items this journal holds. A continued AUTO must start exactly after them.
    pub fn passed(&self) -> usize {
        self.completed.len() + self.unavailable.len()
    }
}

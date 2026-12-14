use super::*;
impl AutoSession {
    /// Silence has an absolute level, never an invented source/output gain.
    /// Authenticate the three actual captures without storing any PCM.
    pub fn accept_silent_return(
        &mut self,
        owner: MeasureTicket,
        t: &RecipeTicket,
        evidence: Vec<CaptureProof>,
        levels_dbfs: [f64; 3],
    ) -> Advance {
        if self.state != Advance::More
            || owner != self.context.ticket
            || self.inflight.as_ref() != Some(t)
            || t.recipe.cell != Cell::Single(Family::NoiseFloor)
            || evidence.len() != 3
            || levels_dbfs.iter().any(|v| !v.is_finite())
        {
            return Advance::Rejected;
        }
        if !self.seal_three(t, &evidence) {
            return Advance::Rejected;
        }
        self.completed.insert(
            t.point.ordinal,
            Observation {
                recipe: t.recipe.clone(),
                receipts: evidence.iter().map(|c| c.receipt).collect(),
                evidence,
                values: levels_dbfs.to_vec(),
                history: None,
            },
        );
        self.advance()
    }

    /// Consume the real spans even when the result lacks an independent
    /// qualification. An unresolved receipt must never be usable twice.
    fn seal_three(&mut self, t: &RecipeTicket, evidence: &[CaptureProof]) -> bool {
        if evidence.len() != 3 {
            return false;
        }
        let mut span = self.last_span;
        let mut seen = BTreeSet::new();
        for proof in evidence {
            if proof.point != t.point
                || proof.plan != t.recipe.plan
                || proof.digest != t.recipe.program_digest
                || proof.frames != t.recipe.frames
                || self.consumed.contains(&proof.receipt)
                || !seen.insert(proof.receipt)
                || span.is_some_and(|(clock, epoch, end)| clock != proof.clock || epoch != proof.epoch || end > proof.first)
            {
                return false;
            }
            let Some(end) = i64::try_from(proof.frames.get())
                .ok()
                .and_then(|n| proof.first.checked_add(n))
            else {
                return false;
            };
            span = Some((proof.clock, proof.epoch, end));
        }
        self.last_span = span;
        self.consumed.extend(seen);
        true
    }
    pub fn unavailable_after_capture(
        &mut self,
        owner: MeasureTicket,
        t: &RecipeTicket,
        evidence: &[CaptureProof],
        reason: String,
    ) -> Advance {
        if self.state != Advance::More
            || owner != self.context.ticket
            || self.inflight.as_ref() != Some(t)
            || !matches!(t.recipe.cell, Cell::Single(Family::Smpte | Family::TwinTone | Family::Alias))
            || reason.trim().is_empty()
            || !self.seal_three(t, evidence)
        {
            return Advance::Rejected;
        }
        self.unavailable(t, reason)
    }
}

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
        let mut span = self.last_span;
        let mut seen = BTreeSet::new();
        for proof in &evidence {
            if proof.point != t.point
                || proof.plan != t.recipe.plan
                || proof.digest != t.recipe.program_digest
                || proof.frames != t.recipe.frames
                || self.consumed.contains(&proof.receipt)
                || !seen.insert(proof.receipt)
                || span.is_some_and(|(clock, epoch, end)| clock != proof.clock || epoch != proof.epoch || end > proof.first)
            {
                return Advance::Rejected;
            }
            let Some(end) = i64::try_from(proof.frames.get())
                .ok()
                .and_then(|n| proof.first.checked_add(n))
            else {
                return Advance::Rejected;
            };
            span = Some((proof.clock, proof.epoch, end));
        }
        self.last_span = span;
        self.consumed.extend(seen);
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
}

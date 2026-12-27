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
                || span.is_some_and(|(clock, epoch, end)| {
                    clock != proof.clock || epoch != proof.epoch || end > proof.first
                })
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
            || !matches!(
                t.recipe.cell,
                Cell::Single(Family::Smpte | Family::TwinTone | Family::Alias)
            )
            || reason.trim().is_empty()
            || !self.seal_three(t, evidence)
        {
            return Advance::Rejected;
        }
        self.unavailable(t, reason)
    }
}

const SYNC_MARKER_MAX_FRAMES: u64 = 4096;

impl AutoSession {
    /// Passive view of an existing observation. This consumes no second
    /// receipt, grants no replay, and cannot be exported as a gain in dB.
    pub fn accept_load(
        &mut self,
        owner: MeasureTicket,
        ordinal: u32,
        source: PointId,
        take: Id,
        timing: crate::measure_processing_load::ProcessingLoadSummary,
        // The written take the callbacks were counted over: the same frames
        // as the callback observer, the sync marker ahead of the body included.
        window_frames: u64,
    ) -> Advance {
        let cell = Cell::Single(Family::Cpu);
        if owner != self.context.ticket
            || self.next_cell() != Some(cell)
            || self.cursor.checked_add(1) != Some(ordinal as usize)
            || source.run != self.context.run
            || source.ordinal >= ordinal
            || !self.consumed.contains(&take)
            || timing.frames
                != self
                    .context
                    .block_frames
                    .unwrap_or(self.context.buffer_frames)
            || timing.sample_rate_hz != self.context.sample_rate
            || timing.median_ms > timing.p99_ms
            || [
                timing.median_ms,
                timing.p99_ms,
                timing.median_budget_percent,
                timing.p99_budget_percent,
            ]
            .iter()
            .any(|v| !v.is_finite() || *v <= 0.)
        {
            return Advance::Rejected;
        }
        let Some(origin) = self.observation(source) else {
            return Advance::Rejected;
        };
        let Some(proof) = origin.evidence.last().copied() else {
            return Advance::Rejected;
        };
        let Some(sync) = window_frames.checked_sub(proof.frames.get()) else {
            return Advance::Rejected;
        };
        if sync > SYNC_MARKER_MAX_FRAMES
            || crate::measure_processing_load::auto_cpu_expected_blocks(
                window_frames,
                timing.frames,
            ) != Some(timing.observations)
            || origin.recipe.cell != Cell::Single(Family::Pink)
            || origin.evidence.len() != 3
            || origin.receipts.len() != 3
            || origin.receipts.last() != Some(&take)
            || proof.receipt != take
            || proof.point != source
            || proof.plan != origin.recipe.plan
            || proof.digest != origin.recipe.program_digest
            || self.completed.contains_key(&ordinal)
            || self.unavailable.contains_key(&ordinal)
        {
            return Advance::Rejected;
        }
        // The observer keeps the first complete callbacks. If most of
        // their span is the sync marker, dropping that prefix leaves less
        // than the marker's own length (at most 4096 frames) of body. Every
        // supported rate is >= 8000; this cannot provide one full second.
        let observed = timing.observations as u64 * u64::from(timing.frames);
        let observed_sync = sync.min(observed);
        if observed_sync > observed - observed_sync {
            return Advance::Rejected;
        }
        let mut context = origin.recipe.clone();
        // Same exact program, not a new stimulus. Keep the original
        // point on the proof; there are no independent audio receipts.
        context.cell = cell;
        self.completed.insert(
            ordinal,
            Observation {
                recipe: context,
                receipts: Vec::new(),
                evidence: vec![proof],
                values: vec![
                    timing.median_ms,
                    timing.p99_ms,
                    timing.median_budget_percent,
                    timing.p99_budget_percent,
                    timing.observations as f64,
                ],
                history: None,
            },
        );
        self.advance()
    }
}

#[cfg(test)]
#[path = "measure_auto_silence_tests.rs"]
mod tests;

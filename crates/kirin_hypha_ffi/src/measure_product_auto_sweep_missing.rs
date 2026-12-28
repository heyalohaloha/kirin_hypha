impl Journey {
    fn accept_missing_sweep(
        &mut self,
        p: &ProductCapture,
        ticket: &RecipeTicket,
        m: &ObservedMetrics,
    ) -> Option<ResultPoint> {
        let r = &ticket.recipe;
        let clock = matches!(&m.reading, Reading::ClockUnstableSweep);
        if !matches!(r.cell, Cell::Single(Family::Sweep | Family::HarmonicSweep))
            || m.receipts.len() != 3
        {
            return None;
        }
        let mut missing = ResultPoint {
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
            count: 3,
            kind: 24,
            qualifier: u32::from(r.cell == Cell::Single(Family::HarmonicSweep))
                + if clock { 2 } else { 0 },
            ..Default::default()
        };
        if !matches!(
            self.session.unavailable(
                ticket,
                if clock {
                    "DELAY UNSTABLE"
                } else {
                    "No independent sweep floor"
                }
                .into()
            ),
            Advance::More | Advance::Complete
        ) {
            return None;
        }
        self.missing = self.missing.checked_add(1)?;
        missing.missing = self.missing;
        Some(missing)
    }
}

impl AutoSession {
    pub fn export(&self) -> Option<Export> {
        if self.completed.is_empty() || !matches!(self.state, Advance::Stopped | Advance::Complete)
        {
            return None;
        }
        let snapshot = Snapshot {
            schema: "hypha.auto.v2",
            context: &self.context,
            plan: &self.queue,
            completed: &self.completed,
            unavailable: &self.unavailable,
            stopped: self.state == Advance::Stopped,
            end: None,
        };
        file::encode(snapshot, "", 0, &BTreeMap::new(), &[], &[])
    }
    pub fn comparison<'a>(
        &'a self,
        current: PointId,
        previous: &'a Self,
        prior: PointId,
    ) -> Option<Comparison<'a>> {
        let a = &self.context;
        let b = &previous.context;
        if current.run != a.run
            || prior.run != b.run
            || a.run == b.run
            || a.ticket == b.ticket
            || a.hypha_version != b.hypha_version
            || a.pair_epoch != b.pair_epoch
            || a.wrapper != b.wrapper
            || a.host != b.host
            || a.sample_rate != b.sample_rate
            || a.buffer_frames != b.buffer_frames
            || a.calibration != b.calibration
            || a.delay_samples != b.delay_samples
        {
            return None;
        }
        let x = self.completed.get(&current.ordinal)?;
        let y = previous.completed.get(&prior.ordinal)?;
        if x.recipe != y.recipe
            || x.history.is_some()
            || y.history.is_some()
            || !matches!(x.recipe.cell, Cell::Static(_) | Cell::Gain(..))
        {
            return None;
        }
        let (m, n) = (x.median(), y.median());
        let delta = (m - n).abs();
        delta.is_finite().then_some(Comparison {
            previous: y,
            current: x,
            changed: delta >= 0.05 - subtraction_roundoff(m, n, 0.05),
        })
    }
}

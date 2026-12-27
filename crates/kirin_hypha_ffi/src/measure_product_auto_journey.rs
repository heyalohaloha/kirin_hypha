// Included by measure_product_auto.rs: the state one AUTO list keeps.
#[derive(Clone)]
pub(super) struct Journey {
    session: AutoSession,
    file_cursor: session::bundle::file::Cursor,
    owner: MeasureTicket,
    first: Prepared,
    pending: Option<RecipeTicket>,
    ceiling: f64,
    baseline: f64,
    delay: Option<f64>,
    // Highest observed repeat-return duration for this list; presentation only.
    forecast_repeat: Option<f64>,
    cursor: u32,
    missing: u32,
    unfound: u32, // of `missing`: nothing to measure, see `controls::Absent`
    gaps: u32,
    timing: resolver::PassiveTiming,
    noise: Option<(kirin_measure::measure_harmonics::HarmonicFloor, u32, bool)>,
    pub(super) compressor: begin::Compressor,
    keep: Arc<kirin_measure::measure_result_owner::MeasureResultOwner>,
    parked: bool,        // true only for the stored copy
    resumed_from: usize, // items kept when a continuation took over; 0 for a new list
    pub(super) trial_run: u64,
    resumes: u16,
    check_reference: bool, // a continued list compares the first safety level
    restarted: bool,       // the setup had changed, so this list began again
    pub(super) pending_dense: Option<super::dense::PendingDense>,
    pub(super) ready_dense: Option<Box<super::dense::DenseRead>>,
    pub(super) ready_added: Option<Box<super::added::AddedRead>>,
    reference: f64, // 1 kHz gain the list began with
}
impl Journey {
    // Describes only the immutable pending item issued by the ordinary AUTO list.
    pub(super) fn current_recipe(&self, capture: &ProductCapture) -> Option<&RecipeTicket> {
        let ticket = self.pending.as_ref()?;
        (self.owner == capture.binding.ticket()
            && !self.parked
            && self.first.pair.generation == capture.spec.pair.generation
            && self.first.pair.plan == capture.spec.pair.plan
            && ticket.recipe.plan.get() == capture.spec.pair.plan
            && self.first.pair.run == ticket.point.run.get()
            && ticket.point.ordinal == self.cursor)
            .then_some(ticket)
    }
}

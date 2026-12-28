impl ApprovedProbeRoute {
    pub(crate) fn covers_route(&self, route: Route) -> bool {
        self.route == route
    }

    pub fn admits_pre(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.pre.matches(observed)
    }

    /// Only for a revoked, already-muted POST after PRE is proven stopped.
    /// This does not admit an output, a capture, or a new measurement.
    pub fn same_tail_format(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.post.format.matches(observed.format)
    }

    pub fn admits_post(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.post.matches(observed)
    }
}

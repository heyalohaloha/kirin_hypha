//! Product mode admission: standalone SIGNAL and AUTO share one judged table.
use super::{approved_probe_pair, ApprovedProbeRoute, ExactHost, ProbeCallbackFormat, Route};

/// 0 is standalone SIGNAL, 1 is AUTO; any other value is refused. AUTO climbs
/// the same -60 dBFS ladder, POST silence proof and return checks before each
/// body as SIGNAL, so a judged family and wrapper opens both (supervisor,
/// 2026-12-22; the owner requires AUTO and SIGNAL in Cubase and Sonar).
/// The common helper still checks both exact hosts, format, route and evidence.
pub fn approved_probe_pair_for_mode(
    automatic: u8,
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    if automatic > 1 {
        return None;
    }
    approved_probe_pair(route, pre_host, pre, post_host, post)
}

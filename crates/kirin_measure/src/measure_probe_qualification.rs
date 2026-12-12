//! Shared U07 identity/format checks. Matching alone never grants playback or mute.
use super::{Route, Wrapper};
use std::num::NonZeroU64;

/// Full, non-RT host identity from the loaded executable and running OS.
/// No prefixes or minimum-version qualifiers. Never discovered on a callback.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ExactHost<'a> {
    pub os_build: &'a str,
    pub process_architecture: &'a str,
    pub executable: &'a str,
    pub version: &'a str,
}

impl ExactHost<'_> {
    pub fn matches(self, observed: ExactHost<'_>) -> bool {
        fn complete(host: ExactHost<'_>) -> bool {
            [
                host.os_build,
                host.process_architecture,
                host.executable,
                host.version,
            ]
            .into_iter()
            .all(|field| !field.trim().is_empty())
        }
        complete(self) && complete(observed) && self == observed
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ProbePrecision {
    Float,
    Double,
}

/// Buffer is the proven DAW setting, not copied from a callback frame count.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct QualifiedProbeFormat {
    pub wrapper: Wrapper,
    pub rate_hz: u32,
    pub buffer_frames: u32,
    pub callback_frames: u32,
    pub channels: u8,
    pub precision: ProbePrecision,
}

impl QualifiedProbeFormat {
    pub fn matches(self, observed: Self) -> bool {
        (8_000..=384_000).contains(&self.rate_hz)
            && self.buffer_frames > 0
            && (1..=4096).contains(&self.callback_frames)
            && (1..=2).contains(&self.channels)
            && self == observed
    }
}

/// One callback observation, including the current engine preparation.
/// Re-entering the same settings after re-prepare is a different observation.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProbeCallbackFormat {
    pub format: QualifiedProbeFormat,
    pub prepare_epoch: NonZeroU64,
}

impl ProbeCallbackFormat {
    pub fn matches(self, observed: Self) -> bool {
        self.prepare_epoch == observed.prepare_epoch && self.format.matches(observed.format)
    }
}

/// The exact host pair is checked once, off the Audio Thread. The immutable
/// admission contains only Copy facts suitable for both callbacks.
pub struct ApprovedProbeRoute {
    route: Route,
    pre: ProbeCallbackFormat,
    post: ProbeCallbackFormat,
}

struct QualifiedRow {
    host: ExactHost<'static>,
    format: QualifiedProbeFormat,
}

// No shipped route is approved until both independent U07 observations exist.
const PROVEN_EXACT_ROWS: &[QualifiedRow] = &[];

/// Non-RT only. A prior call, a same-name host, or one matching side is not evidence.
pub fn approved_probe_pair(
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    approved_pair_in_rows(PROVEN_EXACT_ROWS, route, pre_host, pre, post_host, post)
}

fn approved_pair_in_rows(
    rows: &[QualifiedRow],
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    if !route.valid()
        || !rows.iter().any(|row| {
            row.host.matches(pre_host)
                && row.host.matches(post_host)
                && row.format.matches(pre.format)
                && row.format.matches(post.format)
        })
    {
        return None;
    }
    Some(ApprovedProbeRoute { route, pre, post })
}

#[cfg(test)]
#[path = "measure_probe_qualification_tests.rs"]
mod tests;

impl ApprovedProbeRoute {
    pub(crate) fn covers_route(&self, route: Route) -> bool {
        self.route == route
    }

    pub fn admits_pre(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.pre.matches(observed)
    }

    pub fn admits_post(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.post.matches(observed)
    }
}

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

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum HostFamily {
    LogicPro,
    Cubase,
    Reaper,
    ProTools,
    StudioPro,
    Cakewalk,
    AbletonLive,
}

// Non-RT classification only. Never normalize the two identity observations
// for their comparison with each other, nor for the U07Q qualification pin.
fn host_family(executable: &str) -> Option<HostFamily> {
    // macOS reports the running executable, not the .app name.
    if executable == "Live" {
        return Some(HostFamily::AbletonLive);
    }
    let name: String = executable
        .to_lowercase()
        .chars()
        .filter(char::is_ascii_alphanumeric)
        .collect();
    // Match the new VST3 product families by the whole normalized name.
    // A scanner, background helper or other product is not a DAW family.
    match name.as_str() {
        "studiopro" | "studioproexe" | "studioone" | "studiooneexe" => {
            return Some(HostFamily::StudioPro);
        }
        "sonar" | "sonarexe" | "cakewalk" | "cakewalkexe" => {
            return Some(HostFamily::Cakewalk);
        }
        _ => {}
    }
    [
        ("logicpro", HostFamily::LogicPro),
        ("cubase", HostFamily::Cubase),
        ("reaper", HostFamily::Reaper),
        ("protools", HostFamily::ProTools),
    ]
    .into_iter()
    .find_map(|(prefix, family)| name.starts_with(prefix).then_some(family))
}

// A pair may be listed only after U07 for that DAW family and wrapper.
// 12-15: Logic Pro AU passed U07 (B71, 12-14). Owner decision (P136): open AUTO and SIGNAL
// by the DAW family and wrapper that passed U07, not by exact OS, version or rate.
// Neither a successful probe nor an observed host adds a row.
const APPROVED_FAMILIES: &[(HostFamily, Wrapper)] = &[
    (HostFamily::LogicPro, Wrapper::Au),
    // (HostFamily::Reaper, Wrapper::Vst3),
    // (HostFamily::Cubase, Wrapper::Vst3),
    // (HostFamily::ProTools, Wrapper::Aax),
    // (HostFamily::StudioPro, Wrapper::Vst3),
    // (HostFamily::StudioPro, Wrapper::Au),
    // (HostFamily::Cakewalk, Wrapper::Vst3),
    // (HostFamily::AbletonLive, Wrapper::Vst3),
    // (HostFamily::AbletonLive, Wrapper::Au),
];

/// Non-RT only. A prior call, a same-name host, or one matching side is not evidence.
pub fn approved_probe_pair(
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    approved_pair_in_families(APPROVED_FAMILIES, route, pre_host, pre, post_host, post)
}

fn approved_pair_in_families(
    families: &[(HostFamily, Wrapper)],
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    if families.is_empty()
        || !route.valid()
        || !pre_host.matches(post_host)
        || !pre.format.matches(post.format)
        || !families.contains(&(host_family(pre_host.executable)?, pre.format.wrapper))
    {
        return None;
    }
    // Preparation epochs belong to their respective callbacks, not to a DAW family.
    Some(ApprovedProbeRoute { route, pre, post })
}

// The isolated qualification lane still requires its entire exact pin.
#[cfg(any(test, feature = "u07q"))]
struct QualifiedRow<'a> {
    host: ExactHost<'a>,
    format: QualifiedProbeFormat,
}

#[cfg(any(test, feature = "u07q"))]
fn approved_pair_in_rows(
    rows: &[QualifiedRow<'_>],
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

    /// Only for a revoked, already-muted POST after PRE is proven stopped.
    /// This does not admit an output, a capture, or a new measurement.
    pub fn same_tail_format(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.post.format.matches(observed.format)
    }

    pub fn admits_post(&self, route: Route, observed: ProbeCallbackFormat) -> bool {
        self.route == route && self.post.matches(observed)
    }
}

/// Non-distributable only. The operator pins one passive observation and
/// independently supplies the DAW buffer setting. Never learn a product row.
#[cfg(feature = "u07q")]
pub fn qualification_pair(
    pinned: (ExactHost<'_>, QualifiedProbeFormat),
    route: Route,
    pre: (ExactHost<'_>, ProbeCallbackFormat),
    post: (ExactHost<'_>, ProbeCallbackFormat),
) -> Option<ApprovedProbeRoute> {
    let (host, format) = pinned;
    let mac = host
        .os_build
        .strip_prefix("macOS ")
        .is_some_and(|s| !s.trim().is_empty());
    let win = host
        .os_build
        .strip_prefix("Windows ")
        .is_some_and(|s| !s.trim().is_empty());
    let candidate = match (format.wrapper, host.executable) {
        (Wrapper::Au, "Logic Pro" | "Studio Pro") => mac,
        (Wrapper::Au | Wrapper::Vst3, "Live") => mac,
        (Wrapper::Vst3, "REAPER" | "reaper") => mac || win,
        (Wrapper::Vst3, name)
            if ["Studio Pro", "Studio One"]
                .iter()
                .any(|expected| name.eq_ignore_ascii_case(expected)) =>
        {
            mac || win
        }
        (Wrapper::Vst3, name)
            if ["Sonar", "Cakewalk"]
                .iter()
                .any(|expected| name.eq_ignore_ascii_case(expected)) =>
        {
            win
        }
        // The Windows executable contains its major number. Membership
        // never relaxes the complete name/version pin checked below.
        (Wrapper::Vst3, name) if win => name.strip_prefix("Cubase").is_some_and(|suffix| {
            let major = suffix.strip_prefix(' ').unwrap_or(suffix);
            (1..=2).contains(&major.len()) && major.bytes().all(|b| b.is_ascii_digit())
        }),
        (Wrapper::Aax, "Pro Tools" | "Pro Tools Developer") => mac,
        (Wrapper::Aax, "ProTools") => win,
        _ => false,
    };
    if !candidate
        || !(host.process_architecture == "x86_64" || mac && host.process_architecture == "arm64")
        || format.buffer_frames > 4096
    {
        return None;
    }
    approved_pair_in_rows(
        &[QualifiedRow { host, format }],
        route,
        pre.0,
        pre.1,
        post.0,
        post.1,
    )
}

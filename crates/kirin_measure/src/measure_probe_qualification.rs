//! Shared U07 identity/format checks. Matching alone never grants playback or mute.
use super::{Route, Wrapper};
use std::num::NonZeroU64;

include!("measure_probe_qualification_format.rs");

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
    Bitwig,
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
    // Windows Live runs as "Ableton Live <major> <edition>". Bitwig loads a
    // plug-in in its audio engine or a separate plug-in host, never in the
    // "Bitwig Studio" UI process. Classification is not admission.
    if name.starts_with("abletonlive") {
        return Some(HostFamily::AbletonLive);
    }
    if name.starts_with("bitwigpluginhost") || name.starts_with("bitwigaudioengine") {
        return Some(HostFamily::Bitwig);
    }
    // Match Logic and the new VST3 product families by their whole normalized name.
    // A scanner, background helper or other product is not a DAW family.
    match name.as_str() {
        "logicpro" | "logicprox" => return Some(HostFamily::LogicPro),
        "studiopro" | "studioproexe" | "studioone" | "studiooneexe" => {
            return Some(HostFamily::StudioPro);
        }
        "sonar" | "sonarexe" | "cakewalk" | "cakewalkexe" | "cakewalksonar"
        | "cakewalksonarexe" => {
            return Some(HostFamily::Cakewalk);
        }
        _ => {}
    }
    [
        ("cubase", HostFamily::Cubase),
        ("reaper", HostFamily::Reaper),
        ("protools", HostFamily::ProTools),
    ]
    .into_iter()
    .find_map(|(prefix, family)| name.starts_with(prefix).then_some(family))
}

/// Owner decision (12-14): a family+wrapper that passed U07 opens on its
/// platform for any OS build, DAW version, rate or buffer. The two loaded
/// sides must still be one exact host and one exact callback format.
// Variants are constructed by the supervisor's rows after a U07 judgement.
#[cfg_attr(not(test), allow(dead_code))]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum HostPlatform {
    MacOs,
    Windows,
}

impl HostPlatform {
    fn admits(self, host: ExactHost<'_>) -> bool {
        let (prefix, cpu) = match self {
            Self::MacOs => (
                "macOS ",
                matches!(host.process_architecture, "arm64" | "x86_64"),
            ),
            Self::Windows => ("Windows ", host.process_architecture == "x86_64"),
        };
        let filled = |v: &str| !v.is_empty() && v.trim() == v;
        cpu && filled(host.executable)
            && filled(host.version)
            && host.os_build.strip_prefix(prefix).is_some_and(filled)
    }
}

#[path = "measure_probe_qualification_executable.rs"]
mod executable;
use executable::canonical_executable;

struct ApprovedFamily {
    family: HostFamily,
    wrapper: Wrapper,
    exact_scope: Option<ExactHost<'static>>,
    // Family scope. Never set together with exact_scope.
    platform: Option<HostPlatform>,
    u07_evidence: &'static str,
    u07_sha256: &'static str,
}

impl ApprovedFamily {
    fn matches_platform(&self, host: ExactHost<'_>) -> bool {
        // An exact U07 pin keeps its actual platform/build/version/architecture scope.
        if let Some(exact) = self.exact_scope {
            return self.platform.is_none() && exact.matches(host);
        }
        if let Some(platform) = self.platform {
            return platform.admits(host)
                && host_family(host.executable) == Some(self.family)
                && canonical_executable(self.family, platform, host.executable);
        }
        match (self.family, self.wrapper) {
            (HostFamily::LogicPro, Wrapper::Au) => {
                let Some(build) = host.os_build.strip_prefix("macOS ") else {
                    return false;
                };
                let digits = build.bytes().take_while(u8::is_ascii_digit).count();
                let Some(darwin) = build.get(..digits).and_then(|v| v.parse::<u8>().ok()) else {
                    return false;
                };
                let Some(train) = build.as_bytes().get(digits).copied() else {
                    return false;
                };
                let tail = &build.as_bytes()[digits + 1..];
                let last = tail.last().is_some_and(u8::is_ascii_lowercase);
                let serial = &tail[..tail.len() - usize::from(last)];
                (darwin > 23 || darwin == 23 && train >= b'C')
                    && train.is_ascii_uppercase()
                    && !serial.is_empty()
                    && serial.iter().all(u8::is_ascii_digit)
                    && matches!(host.process_architecture, "arm64" | "x86_64")
            }
            _ => false,
        }
    }
    fn has_evidence_reference(&self) -> bool {
        !self.u07_evidence.is_empty()
            && self.u07_sha256.len() == 64
            && self.u07_sha256.bytes().all(|b| b.is_ascii_hexdigit())
    }
}

// A pair may be listed only after U07 for that DAW family and wrapper.
// Owner decision: admission by family and wrapper; the two loaded sides
// still have to agree. The source reference is review metadata, never runtime I/O.
// A new row after its real-device U07 judgement (supervisor only), e.g.:
//   family: HostFamily::Reaper, wrapper: Wrapper::Vst3, exact_scope: None,
//   platform: Some(HostPlatform::Windows), u07_evidence: "<judge tsv>", u07_sha256: "<sha>"
const APPROVED_FAMILIES: &[ApprovedFamily] = &[
    ApprovedFamily {
        family: HostFamily::LogicPro,
        wrapper: Wrapper::Au,
        exact_scope: None, // existing B71 Logic AU family policy, unchanged
        platform: None,
        u07_evidence: "accept/REAL_1214/U07/B71/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "471d808403d937d1bb3820767a592b84dd4061a7ab5bb7ce9481dc356f48fe40",
    },
    ApprovedFamily {
        family: HostFamily::Cubase,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::Windows),
        u07_evidence: "accept/REAL_1221/U07/CUBASE-WIN-VST3/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "93a70c7a950fdc5f9d8421136a880e90821f62cd604e9a65ad1eed31c6b05e55",
    },
    ApprovedFamily {
        family: HostFamily::Cakewalk,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::Windows),
        u07_evidence: "accept/REAL_1221/U07/SONAR-WIN-VST3/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "ce6e7ca4484b04712cc3ae2ce920e3729f970826eb53f67791277155f58b2c19",
    },
    ApprovedFamily {
        family: HostFamily::Reaper,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::MacOs),
        u07_evidence: "accept/REAL_1224/U07/REAPER-MAC-VST3/SUPERVISOR-JUDGE-R2.tsv",
        u07_sha256: "68377f99c6bab09e277b0d9f78bb890b3457cd8c028765513d737420799a1a95",
    },
    ApprovedFamily {
        family: HostFamily::Reaper,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::Windows),
        u07_evidence: "accept/REAL_1224/U07/REAPER-WIN-VST3/SUPERVISOR-JUDGE-R2.tsv",
        u07_sha256: "e2c8bd219dc0a2d78003e72e01c11a224fbfb74c0d6c3d3fabebc16526940976",
    },
    ApprovedFamily {
        family: HostFamily::StudioPro,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::Windows),
        u07_evidence: "accept/REAL_1224/U07/STUDIOPRO-WIN-VST3/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "6e08de520a04e24da31935ea842553a80db399313a875244a6d45635ed46fc99",
    },
    ApprovedFamily {
        family: HostFamily::ProTools,
        wrapper: Wrapper::Aax,
        exact_scope: None,
        platform: Some(HostPlatform::Windows),
        u07_evidence: "accept/REAL_1224/U07/PROTOOLS-WIN-AAX/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "d79549cbc5750519cda05bc5916761ab4a155cc367b06a7fc950f1a4605d55ad",
    },
    ApprovedFamily {
        family: HostFamily::AbletonLive,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::MacOs),
        u07_evidence: "accept/REAL_1224/U07/LIVE-MAC-VST3/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "aec9075489e501939b41a78ccf76cad118741a6504f29ef9d1ebca427d4858e7",
    },
    ApprovedFamily {
        family: HostFamily::Bitwig,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::MacOs),
        u07_evidence: "accept/REAL_1224/U07/BITWIG-MAC-VST3/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "c0e0fb33b9135e85a6d0144008acc77316301da5e0a9a510001503fa3506ce04",
    },
    ApprovedFamily {
        family: HostFamily::StudioPro,
        wrapper: Wrapper::Vst3,
        exact_scope: None,
        platform: Some(HostPlatform::MacOs),
        u07_evidence: "accept/REAL_1227/U07/STUDIOPRO-MAC-VST3/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "7d47171caf5d76cf5595e49e99628ade65b5b90e43045669cf5d675930593bdd",
    },
    ApprovedFamily {
        family: HostFamily::StudioPro,
        wrapper: Wrapper::Au,
        exact_scope: None,
        platform: Some(HostPlatform::MacOs),
        u07_evidence: "accept/REAL_1227/U07/STUDIOPRO-MAC-AU/SUPERVISOR-JUDGE.tsv",
        u07_sha256: "0b10d57d85e3cdf29c152b307e9ba6c54535f20a950f88669c93d0f73791ecb5",
    },
    // No judgement on the released Pro Tools yet: the pending file says what is missing, and the
    // public table says Checking (scripts/check_stopped_rows_pending.mjs).
    ApprovedFamily {
        family: HostFamily::ProTools,
        wrapper: Wrapper::Aax,
        exact_scope: None,
        platform: Some(HostPlatform::MacOs),
        u07_evidence: "docs/release/1.1.60-stopped-rows-pending.tsv",
        u07_sha256: "a7bfc637c184e5edc83b6ca660c3089d64c6d7d9573ee661bea77773f02b16f2",
    },
];

/// Non-RT only. Whether a row of the shipped table opens this one host and
/// wrapper on its own. It only gates the offer to confirm a device buffer;
/// admission still needs both sides, one format, a route and the buffer proof.
pub fn family_row_open(host: ExactHost<'_>, wrapper: Wrapper) -> bool {
    family_row_open_in(APPROVED_FAMILIES, host, wrapper)
}

fn family_row_open_in(table: &[ApprovedFamily], host: ExactHost<'_>, wrapper: Wrapper) -> bool {
    host_family(host.executable).is_some_and(|family| {
        table
            .iter()
            .any(|row| row.family == family && row.wrapper == wrapper && row.matches_platform(host))
    })
}

/// Non-RT only. A prior call, a same-name host, or one matching side is not evidence.
pub fn approved_probe_pair(
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    approved_pair_in_table(APPROVED_FAMILIES, route, pre_host, pre, post_host, post)
}

#[path = "measure_probe_qualification_mode.rs"]
mod product_mode;
pub use product_mode::approved_probe_pair_for_mode;

// The shipped table and test fixtures share this one lookup.
fn approved_pair_in_table(
    table: &[ApprovedFamily],
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    approved_pair_when(route, pre_host, pre, post_host, post, |family, wrapper| {
        table.iter().any(|row| {
            row.family == family
                && row.wrapper == wrapper
                && row.matches_platform(pre_host)
                && row.has_evidence_reference()
        })
    })
}

fn approved_pair_when(
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
    permits: impl FnOnce(HostFamily, Wrapper) -> bool,
) -> Option<ApprovedProbeRoute> {
    if !route.valid()
        || !pre_host.matches(post_host)
        || !pre.format.matches(post.format)
        || !permits(host_family(pre_host.executable)?, pre.format.wrapper)
    {
        return None;
    }
    // Preparation epochs belong to their respective callbacks, not to a DAW family.
    Some(ApprovedProbeRoute { route, pre, post })
}

#[cfg(test)]
fn approved_pair_in_families(
    families: &[(HostFamily, Wrapper)],
    route: Route,
    pre_host: ExactHost<'_>,
    pre: ProbeCallbackFormat,
    post_host: ExactHost<'_>,
    post: ProbeCallbackFormat,
) -> Option<ApprovedProbeRoute> {
    approved_pair_when(route, pre_host, pre, post_host, post, |family, wrapper| {
        families.contains(&(family, wrapper))
    })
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

include!("measure_probe_approved_route_methods.rs");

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
        (Wrapper::Au, "Logic Pro" | "Studio Pro" | "Studio One" | "REAPER" | "reaper") => mac,
        (Wrapper::Au | Wrapper::Vst3, "Live") => mac,
        (Wrapper::Vst3, "REAPER" | "reaper") => mac || win,
        (Wrapper::Vst3, name)
            if mac && canonical_executable(HostFamily::Bitwig, HostPlatform::MacOs, name) =>
        {
            true
        }
        (Wrapper::Vst3, name)
            if ["Studio Pro", "Studio One"]
                .iter()
                .any(|expected| name.eq_ignore_ascii_case(expected)) =>
        {
            mac || win
        }
        (Wrapper::Vst3, name)
            if ["Sonar", "Cakewalk", "Cakewalk Sonar"]
                .iter()
                .any(|expected| name.eq_ignore_ascii_case(expected)) =>
        {
            win
        }
        // Some Mac versions expose the native name without a major.
        // Only the isolated qualification lane may use this membership.
        (Wrapper::Vst3, "Cubase") if mac => true,
        // The native executable can contain its major number. Membership
        // never relaxes the complete name/version pin checked below.
        (Wrapper::Vst3, name) if win || mac => name.strip_prefix("Cubase").is_some_and(|suffix| {
            let major = suffix.strip_prefix(' ').unwrap_or(suffix);
            let major_number = major.parse::<u8>().ok();
            let version_major = host
                .version
                .split(|c: char| !c.is_ascii_digit())
                .next()
                .unwrap_or("");
            (1..=2).contains(&major.len())
                && !major.starts_with('0')
                && major.bytes().all(|b| b.is_ascii_digit())
                && major_number.is_some()
                && (version_major.is_empty() || version_major.parse::<u8>().ok() == major_number)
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

//! The exact process names a platform row of the shipped table accepts.
use super::{HostFamily, HostPlatform};

// A platform row names the DAW's own audio process. A scanner, bridge,
// beta or helper whose name only starts like the DAW is not that family.
pub(super) fn canonical_executable(family: HostFamily, platform: HostPlatform, name: &str) -> bool {
    let mac = platform == HostPlatform::MacOs;
    let numbered = |prefix: &str| {
        name.strip_prefix(prefix).is_some_and(|rest| {
            let major = rest.strip_prefix(' ').unwrap_or(rest);
            rest.is_empty()
                || ((1..=2).contains(&major.len())
                    && !major.starts_with('0')
                    && major.bytes().all(|b| b.is_ascii_digit()))
        })
    };
    let engine = |prefix: &str| {
        name.strip_prefix(prefix).is_some_and(|arch| {
            !arch.is_empty() && arch.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-')
        })
    };
    match family {
        HostFamily::LogicPro => mac && matches!(name, "Logic Pro" | "Logic Pro X"),
        HostFamily::Reaper => matches!(name, "REAPER" | "reaper"),
        HostFamily::Cubase => numbered("Cubase"),
        HostFamily::ProTools => name == (if mac { "Pro Tools" } else { "ProTools" }),
        HostFamily::StudioPro => matches!(name, "Studio Pro" | "Studio One"),
        HostFamily::Cakewalk => !mac && matches!(name, "Sonar" | "Cakewalk" | "Cakewalk Sonar"),
        HostFamily::AbletonLive => {
            if mac {
                name == "Live"
            } else {
                name.strip_prefix("Ableton Live ").is_some_and(|rest| {
                    let mut words = rest.split(' ');
                    let major = words.next().unwrap_or("");
                    (1..=2).contains(&major.len())
                        && major.bytes().all(|b| b.is_ascii_digit())
                        && words
                            .all(|w| !w.is_empty() && w.bytes().all(|b| b.is_ascii_alphabetic()))
                })
            }
        }
        HostFamily::Bitwig => engine("BitwigPluginHost-") || engine("BitwigAudioEngine-"),
    }
}

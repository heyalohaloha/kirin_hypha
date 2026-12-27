use super::{Facet, FacetBody, Frame, WatchLevels};
use crate::meter_session::{WatchLevelFacts, WatchObservation, WatchRead, METER_STALL_AFTER};
use serde::Serialize;
use std::time::{Instant, SystemTime, UNIX_EPOCH};

pub(crate) fn unix_ms(now: SystemTime) -> Option<u64> {
    let ms = u64::try_from(now.duration_since(UNIX_EPOCH).ok()?.as_millis()).ok()?;
    (ms != 0).then_some(ms)
}

fn path_token_boundary(c: char) -> bool {
    c.is_whitespace()
        || matches!(
            c,
            '(' | '['
                | '{'
                | '<'
                | '"'
                | '\''
                | ':'
                | '='
                | ','
                | ';'
                | '（'
                | '［'
                | '「'
                | '『'
                | '【'
                | '：'
                | '、'
                | '。'
                | '“'
                | '‘'
        )
}

fn windows_path_at_boundary(tail: &str, before: &str, boundary: char) -> bool {
    if tail.starts_with(".\\") || tail.starts_with("..\\") {
        return true;
    }
    let Some(root) = tail.strip_prefix('\\') else {
        return false;
    };
    if root.chars().next().is_none_or(char::is_whitespace) {
        return false;
    }
    // A quote that is attached to a preceding word may belong to an ordinary
    // title. For that ambiguous boundary require another directory separator.
    let quote = matches!(boundary, '"' | '\'' | '「' | '『' | '“' | '‘');
    let attached = before
        .chars()
        .rev()
        .nth(1)
        .is_some_and(|c| !path_token_boundary(c));
    !quote || !attached || root.contains('\\')
}

// Distinguish a path marker from an ordinary interior title slash (e.g. Vox/Dbl).
// Probe the whole control-free name, before truncating its presentation value.
fn contains_path_marker(value: &str) -> bool {
    if value.starts_with('/')
        || value.starts_with("\\")
        || value.starts_with(".\\")
        || value.starts_with("..\\")
        || value.contains("\\..\\")
        || value.contains("\\.\\")
        || value.contains("~/")
        || value.contains("\\\\")
        || value.contains("//")
        || value.as_bytes().windows(3).any(|bytes| {
            bytes[0].is_ascii_alphabetic() && bytes[1] == b':' && matches!(bytes[2], b'/' | b'\\')
        })
    {
        return true;
    }
    let mut previous = None;
    for (offset, ch) in value.char_indices() {
        if matches!(ch, '.' | '\\')
            && previous.is_some_and(|boundary| {
                path_token_boundary(boundary)
                    && windows_path_at_boundary(&value[offset..], &value[..offset], boundary)
            })
        {
            return true;
        }
        if ch == '/' {
            let tail = &value[offset + ch.len_utf8()..];
            let starts_component = tail.chars().next().is_some_and(|c| !c.is_whitespace());
            let token_boundary = previous.is_some_and(path_token_boundary);
            // Common rooted paths also occur directly after Japanese prose without whitespace.
            let inline_root = tail.split_once('/').is_some_and(|(root, _)| {
                [
                    "Users",
                    "Volumes",
                    "private",
                    "tmp",
                    "var",
                    "home",
                    "mnt",
                    "opt",
                    "System",
                    "Library",
                    "Applications",
                ]
                .iter()
                .any(|known| root.eq_ignore_ascii_case(known))
            });
            // After non-Latin prose, an ASCII component followed by another one reads as a rooted path.
            let after_prose = previous.is_some_and(|c: char| !c.is_ascii())
                && tail.split_once('/').is_some_and(|(root, rest)| {
                    !root.is_empty() && root.is_ascii() && !rest.is_empty()
                });
            if starts_component && (token_boundary || inline_root || after_prose) {
                return true;
            }
        }
        previous = Some(ch);
    }
    false
}

// Ordinary whitespace and non-ASCII text are preserved; trim is only for the exclusion probe.
pub(crate) fn sanitize_track_name(input: &str) -> Option<String> {
    let non_control: String = input.chars().filter(|c| !c.is_control()).collect();
    let probe = non_control.trim();
    let email = probe
        .split(|c: char| c.is_whitespace() || matches!(c, '<' | '>' | '(' | ')' | ',' | ';'))
        .any(|token| {
            token.split_once('@').is_some_and(|(local, domain)| {
                !local.is_empty()
                    && domain.split_once('.').is_some_and(|(left, right)| {
                        !left.is_empty() && !right.is_empty() && !domain.contains('@')
                    })
            })
        });
    if probe.is_empty() || probe.contains("://") || contains_path_marker(probe) || email {
        return None;
    }
    Some(non_control.chars().take(80).collect())
}

/// Only the Watch IO worker relates the monotonic observation to wall time.
#[derive(Default)]
pub(super) struct WatchMeterClock {
    highest_stamp: u64,
    latest: Option<(WatchObservation, Option<u64>)>,
    reusing: bool,
    retired: bool,
}

impl WatchMeterClock {
    pub(super) fn retire_observation(&mut self) {
        self.retired = true;
        self.reusing = false;
    }

    pub(super) fn facts(&self) -> WatchLevelFacts {
        self.latest.map(|(seen, _)| seen.facts).unwrap_or_default()
    }

    pub(super) fn read(
        &mut self,
        source: WatchRead,
        now: Instant,
        wall: SystemTime,
    ) -> Option<(WatchLevels, u64)> {
        match source {
            WatchRead::Known(observation) => {
                let same = self.latest.as_ref().is_some_and(|(old, _)| {
                    (
                        old.generation,
                        old.measurement_epoch,
                        old.frames,
                        old.measured_at,
                    ) == (
                        observation.generation,
                        observation.measurement_epoch,
                        observation.frames,
                        observation.measured_at,
                    )
                });
                if same && self.retired {
                    return None;
                }
                if !same {
                    if self
                        .latest
                        .is_some_and(|(old, _)| observation.measured_at < old.measured_at)
                    {
                        return None;
                    }
                    self.retired = false;
                    let stamp = now
                        .checked_duration_since(observation.measured_at)
                        .filter(|age| *age < METER_STALL_AFTER)
                        .and_then(|age| unix_ms(wall.checked_sub(age)?))
                        .filter(|stamp| *stamp >= self.highest_stamp);
                    if let Some(stamp) = stamp {
                        self.highest_stamp = stamp;
                    }
                    self.latest = Some((observation, stamp));
                }
                self.reusing = true;
            }
            WatchRead::Busy if self.reusing => {}
            WatchRead::Unknown => {
                self.retired = true;
                self.reusing = false;
                return None;
            }
            WatchRead::Busy => return None,
        }
        let (observation, stamp) = self.latest?;
        let stamp = stamp?;
        if now.checked_duration_since(observation.measured_at)? >= METER_STALL_AFTER
            || stamp > unix_ms(wall)?
        {
            self.reusing = false;
            return None;
        }
        Some((observation.levels, stamp))
    }
}

#[derive(Serialize)]
pub(super) struct Wire<'a> {
    version: u8,
    pub(super) seq: u64,
    track_name: Option<&'a str>,
    sampled_at_ms: Option<u64>,
    channel_count: usize,
    // Sine-calibrated dBFS. The full-wave average was already multiplied by PI/2.
    vu_dbfs_300ms: Option<Vec<Option<f64>>>,
}

pub(super) fn facet<'a>(frame: &Frame<'a>) -> Option<Facet<'a>> {
    if !(1..=32).contains(&frame.channels) {
        return None;
    }
    let millis = frame.sampled_at_ms.filter(|v| *v != 0);
    let values = millis.and(frame.levels).and_then(|levels| {
        let values: Vec<_> = levels
            .get(..frame.channels)?
            .iter()
            .map(|value| value.filter(|v| v.is_finite()))
            .collect();
        values.iter().any(Option::is_some).then_some(values)
    });
    Facet::new(
        (frame.name, frame.channels),
        FacetBody::Meter(Wire {
            version: 1,
            seq: 0,
            track_name: frame.name,
            sampled_at_ms: millis.filter(|_| values.is_some()),
            channel_count: frame.channels,
            vu_dbfs_300ms: values,
        }),
    )
}

#[derive(Serialize)]
struct SurroundChannel {
    role: &'static str,
    sample_peak_dbfs: Option<f64>,
    clip_events: Option<u64>,
}

#[derive(Serialize)]
struct SurroundProgram {
    lfe_included_in_loudness: bool,
    lufs_m: Option<f64>,
    lufs_s: Option<f64>,
}

#[derive(Serialize)]
struct SurroundWire {
    v: u8,
    layout: &'static str,
    channels: [SurroundChannel; 6],
    program: SurroundProgram,
}

/// What LEVEL shows now. The packet's own `lufs_s` starts again at every loop and seek.
pub(super) fn program_extension(frame: &Frame<'_>) -> Option<String> {
    frame.sampled_at_ms.filter(|at| *at != 0 && !frame.blind)?;
    let heard = frame.levels?.get(..frame.channels.min(2))?;
    heard
        .iter()
        .flatten()
        .any(|v| v.is_finite())
        .then_some(())?;
    let now = frame.facts.program.filter(|_| frame.channels <= 2)?;
    let n = |v: Option<f64>| v.map_or("null".to_owned(), |v| format!("{v:.3}"));
    Some(format!(
        r#","program":{{"v":1,"lufs_m":{},"lufs_s":{},"true_peak":{},"crest":{},"psr":{}}}"#,
        n(now.lufs_m),
        n(now.lufs_s),
        n(now.true_peak),
        n(now.crest),
        n(now.psr)
    ))
}

/// A lowest-priority addition to the already selected legacy meter facet.
pub(super) fn surround_extension(frame: &Frame<'_>) -> Option<String> {
    if frame.channels != 6 || frame.sampled_at_ms.filter(|at| *at != 0).is_none() {
        return None;
    }
    // Preserve the existing sampled_at_ms admission: consumers can associate the
    // extra facts only with a meter observation that the legacy facet identifies.
    if !frame
        .levels?
        .get(..6)?
        .iter()
        .flatten()
        .any(|v| v.is_finite())
    {
        return None;
    }
    let observation = frame.facts.surround_5_1?;
    let payload = SurroundWire {
        v: 1,
        layout: "5.1",
        channels: std::array::from_fn(|i| SurroundChannel {
            role: ["L", "R", "C", "LFE", "Ls", "Rs"][i],
            sample_peak_dbfs: observation.peak_dbfs[i],
            clip_events: observation.clip_events[i],
        }),
        program: SurroundProgram {
            lfe_included_in_loudness: false,
            lufs_m: observation.lufs_m,
            lufs_s: observation.lufs_s,
        },
    };
    let json = serde_json::to_string(&payload).ok()?;
    Some(format!(",\"surround_5_1\":{json}"))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Duration;

    #[test]
    fn changed_epoch_with_same_frames_and_clock_never_reuses_previous_level() {
        let at = Instant::now();
        let wall = UNIX_EPOCH + Duration::from_secs(500);
        let mut clock = WatchMeterClock::default();
        let old = WatchObservation {
            generation: 5,
            measurement_epoch: 1,
            frames: 480,
            measured_at: at,
            levels: [Some(-24.); crate::channel_layout::MAX_ABI_CHANNELS],
            facts: Default::default(),
        };
        let new = WatchObservation {
            measurement_epoch: 2,
            levels: [Some(-12.); crate::channel_layout::MAX_ABI_CHANNELS],
            ..old
        };
        assert_eq!(
            clock.read(WatchRead::Known(old), at, wall).unwrap().0[0],
            Some(-24.)
        );
        assert_eq!(
            clock.read(WatchRead::Known(new), at, wall).unwrap().0[0],
            Some(-12.)
        );
        assert_eq!(
            clock.read(WatchRead::Busy, at, wall).unwrap().0[0],
            Some(-12.)
        );
        assert!(clock.read(WatchRead::Unknown, at, wall).is_none());
        assert!(clock.read(WatchRead::Known(new), at, wall).is_none());
    }

    #[test]
    fn io_clock_keeps_committed_timestamp_and_rejects_stale_and_rollback() {
        let t0 = Instant::now();
        let wall = UNIX_EPOCH + Duration::from_secs(500);
        let mut clock = WatchMeterClock::default();
        let observation = WatchObservation {
            measured_at: t0,
            generation: 1,
            measurement_epoch: 1,
            frames: 14_400,
            levels: [Some(-24.0); crate::channel_layout::MAX_ABI_CHANNELS],
            facts: Default::default(),
        };
        let age = Duration::from_millis(80);
        let first = clock
            .read(WatchRead::Known(observation), t0 + age, wall + age)
            .unwrap();
        assert_eq!(first.1, 500_000);
        assert_eq!(
            clock.read(WatchRead::Busy, t0 + age * 2, wall + age * 2),
            Some(first)
        );
        assert!(clock
            .read(
                WatchRead::Busy,
                t0 + METER_STALL_AFTER,
                wall + METER_STALL_AFTER
            )
            .is_none());
        assert!(clock.read(WatchRead::Busy, t0 + age, wall).is_none());
        let next = WatchObservation {
            measured_at: t0 + age,
            frames: 19_200,
            ..observation
        };
        assert!(clock
            .read(WatchRead::Known(next), t0 + age, wall - age)
            .is_none());
        assert!(
            clock
                .read(WatchRead::Known(next), t0 + age, wall + age)
                .is_none(),
            "repeated read cannot restamp rollback observation"
        );
        assert!(clock
            .read(WatchRead::Unknown, t0 + age, wall + age)
            .is_none());
    }
}

#[cfg(test)]
mod retired_observation_tests {
    use super::*;
    use std::time::Duration;

    #[test]
    fn watch_link_unknown_retires_exact_sample_even_if_shelf_still_knows_it() {
        let at = Instant::now();
        let wall = UNIX_EPOCH + Duration::from_secs(500);
        let mut clock = WatchMeterClock::default();
        let old = WatchObservation {
            generation: 8,
            measurement_epoch: 1,
            frames: 14_400,
            measured_at: at,
            levels: [Some(-20.0); crate::channel_layout::MAX_ABI_CHANNELS],
            facts: Default::default(),
        };
        assert!(clock.read(WatchRead::Known(old), at, wall).is_some());
        assert!(clock.read(WatchRead::Unknown, at, wall).is_none());
        assert!(clock.read(WatchRead::Busy, at, wall).is_none());
        assert!(clock.read(WatchRead::Known(old), at, wall).is_none());
        let dt = Duration::from_millis(50);
        let next = WatchObservation {
            frames: 19_200,
            measured_at: at + dt,
            ..old
        };
        assert!(clock
            .read(WatchRead::Known(next), at + dt, wall + dt)
            .is_some());
    }
}

#[cfg(test)]
#[test]
fn watch_track_name_suppresses_embedded_path_without_hiding_ordinary_slashes() {
    // Build a synthetic macOS home-shaped payload, never a real account path.
    let home_sample = ["/Users", "example", "Take"].join("/");
    let english = format!("Vocal {home_sample}");
    let japanese = format!("収録先は{home_sample}");
    for label in [
        english.as_str(),
        "作業用（/Volumes/SESSION/Take）",
        japanese.as_str(),
        "Keep ~/Session/take",
        "Room: C:\\Session\\Take",
        "控えC:/Session/Take",
        "Channel \\\\server\\Share\\Take",
        "local //server/Share/Take",
        "Track /U\u{0000}sers/example/Take",
        "控え先は/usr/local/Sessions/Take",
        "録音・/data/take",
    ] {
        assert_eq!(
            sanitize_track_name(label),
            None,
            "embedded synthetic path: {label}"
        );
    }
    for label in [
        "Lead vocals",
        "Vox/Dbl",
        "歌/合唱",
        "歌/合唱/低音",
        "Vox / Dbl",
        "日本語トラック",
    ] {
        assert_eq!(sanitize_track_name(label).as_deref(), Some(label));
    }
}

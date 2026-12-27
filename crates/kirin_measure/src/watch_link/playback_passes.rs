//! Optional transport-pass payload. Only the local non-audio producer supplies events.
use serde::Serialize;

const MAX_EVENTS: usize = 8;
const MAX_EXACT_INTEGER: u64 = (1 << 53) - 1;

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct PlaybackPasses {
    v: u8,
    stream_epoch: String,
    events: Vec<PlaybackPassEvent>,
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct PlaybackPassEvent {
    pub seq: u64,
    pub pass: u64,
    pub frame: u64,
    pub rate_hz: u32,
    #[serde(flatten)]
    pub edge: PlaybackPassEdge,
}

#[derive(Clone, Debug, PartialEq, Serialize)]
#[serde(tag = "edge", rename_all = "snake_case")]
pub enum PlaybackPassEdge {
    Start,
    Stop {
        end: PlaybackPassEnd,
        audible_frames: Option<u64>,
        metrics: PlaybackPassMetrics,
    },
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum PlaybackPassEnd {
    TransportStop,
    Interrupted,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize)]
pub struct PlaybackPassMetrics {
    pub lufs_i: Option<f64>,
    pub lra_lu: Option<f64>,
    pub max_true_peak_dbtp: Option<f64>,
}

impl PlaybackPasses {
    pub fn new(stream_epoch: &str, mut events: Vec<PlaybackPassEvent>) -> Option<Self> {
        if stream_epoch.is_empty()
            || stream_epoch.len() > 40
            || !stream_epoch
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || b == b'-')
            || events.is_empty()
            || events
                .windows(2)
                .any(|e| e[0].seq >= e[1].seq || e[0].frame > e[1].frame)
        {
            return None;
        }
        let mut starts = std::collections::HashMap::new();
        for e in &mut events {
            if !(1..=MAX_EXACT_INTEGER).contains(&e.seq)
                || !(1..=MAX_EXACT_INTEGER).contains(&e.pass)
                || e.frame > MAX_EXACT_INTEGER
                || !(8_000..=768_000).contains(&e.rate_hz)
            {
                return None;
            }
            if matches!(&e.edge, PlaybackPassEdge::Start) {
                starts.insert(e.pass, (e.frame, e.rate_hz));
            }
            if let PlaybackPassEdge::Stop {
                end,
                audible_frames,
                metrics,
            } = &mut e.edge
            {
                if audible_frames.is_some_and(|n| n > MAX_EXACT_INTEGER) {
                    return None;
                }
                let usable = *end == PlaybackPassEnd::TransportStop && *audible_frames != Some(0);
                let metric = |x: Option<f64>| x.filter(|v| usable && v.is_finite());
                metrics.lufs_i = metric(metrics.lufs_i);
                let settled = starts.remove(&e.pass).is_some_and(|(start, rate)| {
                    rate == e.rate_hz && e.frame.saturating_sub(start) >= u64::from(rate) * 60
                });
                metrics.lra_lu = metric(metrics.lra_lu)
                    .filter(|_| settled)
                    .map(|v| (v * 10.0).round() / 10.0);
                metrics.max_true_peak_dbtp = metric(metrics.max_true_peak_dbtp);
            }
        }
        events.drain(..events.len().saturating_sub(MAX_EVENTS));
        Some(Self {
            v: 1,
            stream_epoch: stream_epoch.to_owned(),
            events,
        })
    }

    pub(super) fn fitting_json(&self, available: usize) -> Option<String> {
        #[derive(Serialize)]
        struct Wire<'a> {
            v: u8,
            stream_epoch: &'a str,
            events: &'a [PlaybackPassEvent],
        }
        for start in 0..self.events.len() {
            let serial = serde_json::to_string(&Wire {
                v: self.v,
                stream_epoch: &self.stream_epoch,
                events: &self.events[start..],
            })
            .ok()?;
            if serial.len() <= available {
                return Some(serial);
            }
        }
        None
    }
}

pub(super) fn add_to_watch(
    wire: &mut String,
    insert_at: Option<usize>,
    omitted_mix: bool,
    seq: u64,
    sampled_at_ms: u64,
    passes: &PlaybackPasses,
    limit: usize,
) {
    let (at, prefix, suffix) = if let Some(at) = insert_at {
        (at, "\"playback_passes\":".to_owned(), ",")
    } else if !omitted_mix {
        (
            wire.len() - 1,
            format!(",\"mix_display\":{{\"version\":1,\"seq\":{seq},\"sampled_at_ms\":{sampled_at_ms},\"playback_passes\":"),
            "}",
        )
    } else {
        return;
    };
    let available = limit
        .saturating_sub(wire.len())
        .saturating_sub(prefix.len() + suffix.len());
    if let Some(serial) = passes.fitting_json(available) {
        wire.insert_str(at, &format!("{prefix}{serial}{suffix}"));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn events() -> PlaybackPasses {
        PlaybackPasses::new(
            "synthetic-epoch",
            (1..=8)
                .map(|seq| PlaybackPassEvent {
                    seq,
                    pass: seq,
                    frame: seq * 480,
                    rate_hz: 48_000,
                    edge: PlaybackPassEdge::Start,
                })
                .collect(),
        )
        .unwrap()
    }

    #[test]
    fn playback_passes_trim_oldest_without_dropping_measurement_fields() {
        let baseline = serde_json::json!({
            "mix_display": {"level":1, "space":"x".repeat(16070),
                            "spectrum": {"bands":"x", "bands_side":"y"}}
        })
        .to_string();
        let at = baseline.find(r#""mix_display":{"#).unwrap() + r#""mix_display":{"#.len();
        let mut wire = baseline.clone();
        add_to_watch(&mut wire, Some(at), false, 1, 100, &events(), 16_384);
        assert!(wire.len() <= 16_384);
        let first: serde_json::Value = serde_json::from_str(&baseline).unwrap();
        let mut after: serde_json::Value = serde_json::from_str(&wire).unwrap();
        let retained = after["mix_display"]
            .as_object_mut()
            .unwrap()
            .remove("playback_passes")
            .unwrap();
        assert_eq!(
            retained["events"].as_array().unwrap().last().unwrap()["seq"],
            8
        );
        assert!(retained["events"][0]["seq"].as_u64().unwrap() > 1);
        assert_eq!(after, first);
    }

    #[test]
    fn playback_passes_keep_stop_edges_and_null_unavailable_metrics() {
        let edge = |seq, frame, edge| PlaybackPassEvent {
            seq,
            pass: 1,
            frame,
            rate_hz: 48_000,
            edge,
        };
        let passes = PlaybackPasses::new(
            "epoch-a",
            vec![
                edge(3, 100_000, PlaybackPassEdge::Start),
                edge(
                    4,
                    568_000,
                    PlaybackPassEdge::Stop {
                        end: PlaybackPassEnd::TransportStop,
                        audible_frames: Some(0),
                        metrics: PlaybackPassMetrics {
                            lufs_i: Some(-19.0),
                            lra_lu: Some(f64::NAN),
                            max_true_peak_dbtp: None,
                        },
                    },
                ),
            ],
        )
        .unwrap();
        let wire: serde_json::Value =
            serde_json::from_str(&passes.fitting_json(4096).unwrap()).unwrap();
        assert_eq!(wire["events"][0]["edge"], "start");
        assert_eq!(wire["events"][1]["edge"], "stop");
        assert_eq!(
            wire["events"][1]["frame"].as_u64().unwrap()
                - wire["events"][0]["frame"].as_u64().unwrap(),
            468_000
        );
        assert_eq!(wire["events"][1]["audible_frames"], 0);
        assert!(wire["events"][1]["metrics"]["lufs_i"].is_null());
        assert!(wire["events"][1]["metrics"]["lra_lu"].is_null());
    }

    #[test]
    fn playback_passes_leave_old_wire_untouched_when_nothing_fits() {
        let mut wire = String::from(r#"{"mix_display":{"level":1}}"#);
        let original = wire.clone();
        let len = wire.len();
        add_to_watch(&mut wire, Some(16), false, 1, 100, &events(), len);
        assert_eq!(wire, original);
        let mut wire = String::from(r#"{"v":2}"#);
        add_to_watch(&mut wire, None, false, 1, 100, &events(), 16_384);
        let parsed: serde_json::Value = serde_json::from_str(&wire).unwrap();
        assert_eq!(
            parsed["mix_display"]["playback_passes"]["events"][0]["seq"],
            1
        );
        assert_eq!(parsed["mix_display"]["sampled_at_ms"], 100);
    }
}

#[cfg(test)]
#[test]
fn short_or_unpaired_playback_passes_do_not_export_lra() {
    let run = |frames: u64, include_start: bool, lra: Option<f64>| {
        let mut events = Vec::new();
        if include_start {
            events.push(PlaybackPassEvent {
                seq: 1,
                pass: 1,
                frame: 0,
                rate_hz: 48_000,
                edge: PlaybackPassEdge::Start,
            });
        }
        events.push(PlaybackPassEvent {
            seq: 2,
            pass: 1,
            frame: frames,
            rate_hz: 48_000,
            edge: PlaybackPassEdge::Stop {
                end: PlaybackPassEnd::TransportStop,
                audible_frames: Some(frames),
                metrics: PlaybackPassMetrics {
                    lufs_i: Some(-20.0),
                    lra_lu: lra,
                    max_true_peak_dbtp: Some(-3.0),
                },
            },
        });
        let result = PlaybackPasses::new("lra-test", events).unwrap();
        let value = serde_json::to_value(result).unwrap();
        let last = value["events"].as_array().unwrap().last().unwrap();
        last["metrics"]["lra_lu"].as_f64()
    };
    assert_eq!(run(48_000 * 20, true, Some(0.0)), None);
    assert_eq!(run(48_000 * 599 / 10, true, Some(1.2)), None);
    assert_eq!(run(48_000 * 601 / 10, true, Some(1.2)), Some(1.2));
    assert_eq!(run(48_000 * 601 / 10, true, None), None);
    assert_eq!(run(48_000 * 601 / 10, false, Some(1.2)), None);
}

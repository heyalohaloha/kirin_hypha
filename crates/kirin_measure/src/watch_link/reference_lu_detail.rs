//! One current Reference revision; independent absolute windows and qualified pair.
use super::{Metadata, WatchMetadata};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct ReferenceLuDetailInput {
    pub revision: u64,
    pub role: u8,
    pub zero_scope: u8,
    pub picked_window: u8,
    pub zero_lufs: f64,
    pub set_band: [f64; 3],
    pub follow: [f64; 2],
    pub follow_sample: Option<i64>,
    pub follow_rate: u32,
    pub levels: [Option<f64>; 3],
    pub pair: Option<(super::TimePairInput, Option<f64>)>,
}
#[derive(Default, Serialize)]
struct Level {
    absolute_lufs: Option<f64>,
    delta_lu: Option<f64>,
}
#[derive(Default, Serialize)]
struct Windows {
    m: Level,
    s: Level,
    i: Level,
}
#[derive(Serialize)]
struct Band {
    low: f64,
    median: f64,
    high: f64,
}
#[derive(Serialize)]
struct Follow {
    follow_m_ref_lufs: Option<f64>,
    follow_s_ref_lufs: Option<f64>,
    source_sample: i64,
    source_rate_hz: u32,
    scope: &'static str,
}
#[derive(Serialize)]
struct Pair {
    pair_ref_lufs: f64,
    pair_delta_lu: f64,
    end_sample_exclusive: i64,
    sample_rate_hz: u32,
    channels: u8,
    clock: &'static str,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    reference_revision: u64,
    set_cue_role: &'static str,
    scope: Option<&'static str>,
    zero_lufs: Option<f64>,
    window: &'static str,
    lu: Windows,
    set_band_lufs: Option<Band>,
    follow: Option<Follow>,
    pair: Option<Pair>,
}
pub(super) struct Stamp {
    revision: u64,
    at: Instant,
    pair_deadline: Option<Instant>,
    json: String,
    without_pair: Option<String>,
    without_live: String,
}
fn number(input: f64) -> Option<f64> {
    (-400.0..=400.0).contains(&input).then(|| {
        let n = (input * 100.0).round() / 100.0;
        if n == 0.0 {
            0.0
        } else {
            n
        }
    })
}
impl WatchMetadata {
    pub fn observe_reference_lu_detail(&self, input: Option<ReferenceLuDetailInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let gate = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire);
        let now = Instant::now();
        let next = input
            .filter(|p| {
                gate && p.revision > 0
                    && matches!(p.role, 1 | 2)
                    && p.picked_window <= 2
                    && row
                        .reference_lu
                        .as_ref()
                        .is_some_and(|v| v.revision() == p.revision)
            })
            .and_then(|p| {
                let zero = number(p.zero_lufs);
                let value = |i: usize| {
                    let absolute_lufs = p.levels[i].and_then(number);
                    Level {
                        absolute_lufs,
                        // Preserve full input precision, but a rejected observation cannot supply a delta.
                        delta_lu: absolute_lufs
                            .zip(zero)
                            .and_then(|_| p.levels[i])
                            .and_then(|level| number(level - p.zero_lufs)),
                    }
                };
                let [low, med, high] = p.set_band;
                let band = (low <= med && med <= high)
                    .then(|| {
                        Some(Band {
                            low: number(low)?,
                            median: number(med)?,
                            high: number(high)?,
                        })
                    })
                    .flatten();
                let follow = p
                    .follow_sample
                    .filter(|_| p.picked_window != 2)
                    .filter(|sample| (0..=9_007_199_254_740_991).contains(sample))
                    .filter(|_| (8000..=384_000).contains(&p.follow_rate))
                    .and_then(|sample| {
                        let [m, s] = p.follow.map(number);
                        (m.is_some() || s.is_some()).then_some(Follow {
                            follow_m_ref_lufs: m,
                            follow_s_ref_lufs: s,
                            source_sample: sample,
                            source_rate_hz: p.follow_rate,
                            scope: "source",
                        })
                    });
                let mut deadline = None;
                let pair = p.pair.as_ref().and_then(|(pair, delta)| {
                    if pair.until <= now
                        || !matches!(pair.channels, 1 | 2)
                        || !(8000..=384_000).contains(&pair.rate)
                        || !matches!(pair.clock, 1 | 2)
                        || pair.endpoint.unsigned_abs() > 9_007_199_254_740_991
                    {
                        return None;
                    }
                    let row = Pair {
                        pair_ref_lufs: zero?,
                        pair_delta_lu: delta.and_then(number)?,
                        end_sample_exclusive: pair.endpoint,
                        sample_rate_hz: pair.rate,
                        channels: pair.channels,
                        clock: if pair.clock == 1 { "project" } else { "render" },
                    };
                    deadline = Some(pair.until);
                    Some(row)
                });
                let mut data = Wire {
                    version: 1,
                    reference_revision: p.revision,
                    set_cue_role: if p.role == 1 { "B" } else { "C" },
                    scope: match p.zero_scope {
                        1 => Some("cue"),
                        2 => Some("song"),
                        _ => None,
                    },
                    zero_lufs: zero,
                    window: match p.picked_window {
                        0 => "m",
                        1 => "s",
                        _ => "i",
                    },
                    lu: Windows {
                        m: value(0),
                        s: value(1),
                        i: value(2),
                    },
                    set_band_lufs: band,
                    follow,
                    pair,
                };
                let json = serde_json::to_string(&data)
                    .ok()
                    .filter(|v| v.len() <= 2048)?;
                let without_pair = if data.pair.take().is_some() {
                    serde_json::to_string(&data).ok()
                } else {
                    None
                };
                data.lu = Windows::default();
                data.follow = None;
                let without_live = serde_json::to_string(&data)
                    .ok()
                    .filter(|v| v.len() <= 2048)?;
                Some(Arc::new(Stamp {
                    revision: p.revision,
                    at: now,
                    pair_deadline: deadline,
                    json,
                    without_pair,
                    without_live,
                }))
            });
        if next.is_some() || row.reference_lu_detail.is_some() {
            Arc::make_mut(&mut row).reference_lu_detail = next;
        }
    }
}
pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    selected_mix_revision: Option<u64>,
    now: Instant,
    max: usize,
    live_signal: bool,
) {
    let Some(p) = row.reference_lu_detail.as_ref() else {
        return;
    };
    // L3 is an extension of the Reference actually selected for this packet,
    // not an independent fallback if MIX was omitted or carries another revision.
    if selected_mix_revision != Some(p.revision)
        || !row
            .reference_lu
            .as_ref()
            .is_some_and(|lu| lu.revision() == p.revision)
        || !now
            .checked_duration_since(p.at)
            .is_some_and(|age| age < Duration::from_millis(700))
    {
        return;
    }
    let json = if !live_signal {
        &p.without_live
    } else if p.pair_deadline.is_some_and(|end| now >= end) {
        let Some(fallback) = p.without_pair.as_ref() else {
            return;
        };
        fallback
    } else {
        &p.json
    };
    const KEY: &str = ",\"reference_lu_detail\":";
    if wire.len() + KEY.len() + json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(json);
        wire.push('}');
    }
}

//! Watch projection of the current exact TIME join, not a second comparison.
use super::{Metadata, WatchMetadata, WatchView};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct TimePairInput {
    pub until: Instant,
    pub endpoint: i64,
    pub rate: u32,
    pub channels: u8,
    pub clock: u8,
    pub pre: [Option<f64>; 4],
    pub post: [Option<f64>; 4],
    pub delta: [Option<f64>; 4],
}
pub struct TimeW5Input {
    pub until: Instant,
    pub endpoint: i64,
    pub delay: u32,
    pub values: [Option<f64>; 4],
}
#[derive(Serialize)]
struct W5Values {
    lufs_m_lu: Option<f64>,
    lufs_s_lu: Option<f64>,
    true_peak_db: Option<f64>,
    crest_db: Option<f64>,
}
#[derive(Serialize)]
struct Values {
    lufs_m: Option<f64>,
    lufs_s: Option<f64>,
    true_peak: Option<f64>,
    psr: Option<f64>,
}
#[derive(Serialize)]
struct Section {
    end_sample_exclusive: i64,
    sample_rate_hz: u32,
    channels: u8,
    clock: &'static str,
}
#[derive(Serialize)]
struct Pair {
    pre: Values,
    post: Values,
    delta: Values,
    section: Section,
}
#[derive(Serialize)]
struct Psr {
    psr_delta_db: Option<f64>,
    end_sample_exclusive: i64,
}
#[derive(Serialize)]
struct Latency {
    pdc_samples: Option<u32>,
    window_match: Option<bool>,
    w5_level_delta: Option<W5Values>,
}
#[derive(Serialize)]
struct Cycle {
    cycle_state: &'static str,
    level_delta_state: &'static str,
    end_sample_exclusive: Option<i64>,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    paired_time: Option<Pair>,
    psr: Option<Psr>,
    latency: Latency,
    cycle: Cycle,
}
pub(super) struct StampedTimePair {
    until: Instant,
    json: String,
}

impl TimePairInput {
    fn clean(&self) -> Option<Pair> {
        if !(8000..=384_000).contains(&self.rate)
            || !matches!(self.channels, 1 | 2)
            || self.endpoint.unsigned_abs() > 9_007_199_254_740_991
            || !matches!(self.clock, 1 | 2)
        {
            return None;
        }
        let mut sides = [self.pre, self.post, self.delta];
        for i in 0..4 {
            if !sides
                .iter()
                .all(|row| row[i].is_some_and(|value| (-400.0..=400.0).contains(&value)))
            {
                for row in &mut sides {
                    row[i] = None;
                }
            }
        }
        if sides[2].iter().all(Option::is_none) {
            return None;
        }
        let values = |row: [Option<f64>; 4]| {
            let row = row.map(|value| {
                value.map(|v| {
                    let n = (v * 100.0).round() / 100.0;
                    if n == 0.0 {
                        0.0
                    } else {
                        n
                    }
                })
            });
            Values {
                lufs_m: row[0],
                lufs_s: row[1],
                true_peak: row[2],
                psr: row[3],
            }
        };
        Some(Pair {
            pre: values(sides[0]),
            post: values(sides[1]),
            delta: values(sides[2]),
            section: Section {
                end_sample_exclusive: self.endpoint,
                sample_rate_hz: self.rate,
                channels: self.channels,
                clock: if self.clock == 1 { "project" } else { "render" },
            },
        })
    }
}
impl WatchMetadata {
    pub fn observe_time_pair_proof(
        &self,
        live: bool,
        native_block: u8,
        input: Option<TimePairInput>,
        w5: Option<TimeW5Input>,
    ) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = live
            && row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::is_time_or_level_pair);
        let now = Instant::now();
        let blocked = matches!(native_block, 1 | 2);
        let w5 = w5.filter(|w| {
            !blocked
                && w.until > now
                && w.delay != 0
                && w.endpoint.unsigned_abs() <= 9_007_199_254_740_991
        });
        // An admitted W5 observation is the source of the currently displayed
        // LEVEL values. Do not replace it with an ordinary pair that became
        // ready between reading the display and staging the Watch packet.
        let paired_time = input
            .as_ref()
            .filter(|p| !blocked && w5.is_none() && p.until > now)
            .and_then(TimePairInput::clean);
        let pair_until = input
            .as_ref()
            .filter(|_| paired_time.is_some())
            .map(|p| p.until);
        let until = w5
            .as_ref()
            .map(|w| w.until)
            .or(pair_until)
            .unwrap_or(now + Duration::from_millis(600));
        let data = allowed
            .then(|| {
                let w5 = w5.as_ref();
                let endpoint = paired_time
                    .as_ref()
                    .map(|pair| pair.section.end_sample_exclusive)
                    .or_else(|| w5.map(|w| w.endpoint));
                let psr = paired_time.as_ref().map(|pair| Psr {
                    psr_delta_db: pair.delta.psr,
                    end_sample_exclusive: pair.section.end_sample_exclusive,
                });
                Wire {
                    version: 1,
                    psr,
                    latency: Latency {
                        pdc_samples: w5.map(|w| w.delay),
                        window_match: (paired_time.is_some() || w5.is_some()).then_some(true),
                        w5_level_delta: w5.map(|w| {
                            let v = w.values.map(|v| {
                                v.filter(|n| (-400.0..=400.0).contains(n)).map(|v| {
                                    let n = (v * 100.0).round() / 100.0;
                                    if n == 0.0 {
                                        0.0
                                    } else {
                                        n
                                    }
                                })
                            });
                            W5Values {
                                lufs_m_lu: v[0],
                                lufs_s_lu: v[1],
                                true_peak_db: v[2],
                                crest_db: v[3],
                            }
                        }),
                    },
                    cycle: Cycle {
                        cycle_state: match native_block {
                            1 => "aax_loop",
                            2 => "au_cycle",
                            _ => "unknown",
                        },
                        level_delta_state: if blocked {
                            "blocked"
                        } else if paired_time.is_some() || w5.is_some() {
                            "qualified"
                        } else {
                            "unknown"
                        },
                        end_sample_exclusive: endpoint,
                    },
                    paired_time,
                }
            })
            .and_then(|v| serde_json::to_string(&v).ok())
            .filter(|json| json.len() <= 2048)
            .filter(|_| until > now)
            .map(|json| Arc::new(StampedTimePair { until, json }));
        if data.is_some() || row.time_pair_proof.is_some() {
            Arc::make_mut(&mut row).time_pair_proof = data;
        }
    }
}
pub(super) fn append(wire: &mut String, row: &Metadata, now: Instant, max: usize) {
    let Some(p) = row.time_pair_proof.as_ref() else {
        return;
    };
    const KEY: &str = ",\"time_pair_proof\":";
    if now < p.until && wire.len() + KEY.len() + p.json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&p.json);
        wire.push('}');
    }
}

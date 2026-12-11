//! The PRE baseline lease and POST's current exact PRE pair are different facts.
use super::{Metadata, WatchMetadata, WatchView};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct PreNeedleInput {
    pub face: u8,
    pub status: u8,
    pub reference_revision: u64,
    pub post: bool,
    pub epoch: Option<u64>,
    pub generation: Option<u64>,
    pub until: Option<Instant>,
    pub pre_now_db: Option<f64>,
    pub psr_preparing: bool,
}
pub(super) struct Stamp {
    until: Instant,
    json: String,
    without_live: String,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    publisher_role: &'static str,
    face: &'static str,
    needle_ready: &'static str,
    reference_revision: Option<u64>,
    reference_aperture_samples: Option<u32>,
    measurement_epoch: Option<u64>,
    observation_generation: Option<u64>,
    pre_psr_state: &'static str,
    pre_psr_db: Option<f64>,
    hold_state: &'static str,
    pre_crest_live_db: Option<f64>,
    pre_crest_hold_db: Option<f64>,
}
impl WatchMetadata {
    pub fn observe_pre_needle(&self, input: Option<PreNeedleInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::is_sharp_needle);
        let now = Instant::now();
        let result = input
            .filter(|n| {
                allowed
                    && matches!(n.face, 2..=4)
                    && n.status <= 3
                    && (!n.post || n.face != 4)
                    && n.reference_revision <= 9_007_199_254_740_991
            })
            .and_then(|n| {
                let ready = n.status == 2 && n.reference_revision > 0;
                let fresh = n.until.is_some_and(|expiry| expiry > now);
                let value = n
                    .pre_now_db
                    .filter(|v| n.post && ready && fresh && (-400.0..=400.0).contains(v))
                    .map(|v| {
                        let rounded = (v * 100.0).round() / 100.0;
                        if rounded == 0.0 {
                            0.0
                        } else {
                            rounded
                        }
                    });
                let psr = (n.face == 2).then_some(value).flatten();
                let crest = (n.face == 3).then_some(value).flatten();
                let mut facts = Wire {
                    version: 1,
                    publisher_role: if n.post { "POST" } else { "PRE" },
                    face: match n.face {
                        2 => "PSR",
                        3 => "CREST",
                        _ => "SHARP",
                    },
                    needle_ready: match n.status {
                        1 => "preparing",
                        2 if ready => "ready",
                        3 => "unmeasured",
                        _ => "unavailable",
                    },
                    reference_revision: (n.reference_revision > 0).then_some(n.reference_revision),
                    reference_aperture_samples: None,
                    measurement_epoch: n.epoch,
                    observation_generation: n.generation,
                    pre_psr_state: if psr.is_some() {
                        "ready"
                    } else if n.face == 2 && n.post && ready && fresh && n.psr_preparing {
                        "preparing"
                    } else {
                        "missing"
                    },
                    pre_psr_db: psr,
                    hold_state: if crest.is_some() {
                        "live_only"
                    } else {
                        "unavailable"
                    },
                    pre_crest_live_db: crest,
                    pre_crest_hold_db: None,
                };
                let until = n
                    .until
                    .unwrap_or(now + Duration::from_millis(600))
                    .min(now + Duration::from_millis(600));
                let json = serde_json::to_string(&facts)
                    .ok()
                    .filter(|v| v.len() <= 1024 && until > now)?;
                facts.measurement_epoch = None;
                facts.observation_generation = None;
                facts.pre_psr_state = "missing";
                facts.pre_psr_db = None;
                facts.hold_state = "unavailable";
                facts.pre_crest_live_db = None;
                let without_live = serde_json::to_string(&facts)
                    .ok()
                    .filter(|v| v.len() <= 1024)?;
                Some(Arc::new(Stamp {
                    until,
                    json,
                    without_live,
                }))
            });
        if result.is_some() || row.meter_pre_needle.is_some() {
            Arc::make_mut(&mut row).meter_pre_needle = result;
        }
    }
}
pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    now: Instant,
    max: usize,
    live_signal: bool,
) {
    let Some(p) = row.meter_pre_needle.as_ref() else {
        return;
    };
    const KEY: &str = ",\"meter_pre_needle\":";
    let json = if live_signal {
        &p.json
    } else {
        &p.without_live
    };
    if p.until > now && wire.len() + KEY.len() + json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(json);
        wire.push('}');
    }
}

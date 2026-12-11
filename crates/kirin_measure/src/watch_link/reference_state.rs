//! Read-only Reference pane facts. The producer sends opaque selection IDs, never asset paths.
use super::{Metadata, WatchMetadata};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct ReferenceStateInput {
    pub revision: u64,
    pub keys: [u64; 5], // set, check, song, cue, displayed scope
    pub role: u8,
    pub label_allowed: bool,
    pub cue_selected: bool,
    pub measure_state: u8,
    pub sample_rate: u32,
    pub cue: [i64; 2],
    pub song_end: i64,
    pub follow_mode: u8,
    pub follow_offset_s: f64,
    pub loop_known: bool,
    pub loop_enabled: bool,
    pub a_window_blocks: u32,
    pub view_names: [u8; 3],
    pub view_ready: [u8; 3],
}
#[derive(Serialize)]
struct Selection {
    set_key: Option<String>,
    check_key: Option<String>,
    song_key: Option<String>,
    cue_key: Option<String>,
    label: Option<String>,
    role: &'static str,
}
#[derive(Serialize)]
struct CheckView {
    id: &'static str,
    view_ready: Option<bool>,
}
#[derive(Serialize)]
struct Span {
    start_sample: i64,
    end_sample_exclusive: i64,
}
#[derive(Serialize)]
struct Scope {
    kind: &'static str,
    scope_key: Option<String>,
    source_rate_hz: Option<u32>,
    cue: Option<Span>,
    song: Option<Span>,
    measure_state: &'static str,
}
#[derive(Serialize)]
struct Loop {
    loop_enabled: bool,
    cue_key: String,
    scope: &'static str,
}
#[derive(Serialize)]
struct Follow {
    follow_a: bool,
    role: &'static str,
    follow_offset_s: Option<f64>,
}
#[derive(Serialize)]
struct AWindow {
    a_window_blocks: u32,
    role: &'static str,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    reference_revision: u64,
    selection: Selection,
    check_views: Vec<CheckView>,
    scope: Scope,
    r#loop: Option<Loop>,
    follow_a: Follow,
    a_window: Option<AWindow>,
}
pub(super) struct Stamp {
    revision: u64,
    role: u8,
    at: Instant,
    json: String,
}
fn span(start: i64, end: i64) -> Option<Span> {
    (start >= 0 && end > start && end <= 9_007_199_254_740_991).then_some(Span {
        start_sample: start,
        end_sample_exclusive: end,
    })
}
impl ReferenceStateInput {
    fn wire(self, label: Option<&str>, opened: u64) -> Option<Wire> {
        let key = |id| super::reference_opaque::key(opened, id);
        let safe = [
            "waveform",
            "spectrum_full",
            "spectrum_low",
            "balance",
            "loudness",
            "dynamics",
            "transient",
            "stereo",
        ];
        let role = match self.role {
            1 => "B",
            2 => "C",
            3 => "V",
            _ => return None,
        };
        let mut check_views = Vec::with_capacity(3);
        if self.role == 2 {
            for (id, readiness) in self.view_names.into_iter().zip(self.view_ready) {
                let Some(id) = id.checked_sub(1).and_then(|i| safe.get(usize::from(i))) else {
                    continue;
                };
                if check_views.iter().any(|entry: &CheckView| entry.id == *id) {
                    continue;
                }
                check_views.push(CheckView {
                    id: *id,
                    view_ready: match readiness {
                        1 => Some(false),
                        2 => Some(true),
                        _ => None,
                    },
                });
            }
        }
        let rate = (8000..=384_000)
            .contains(&self.sample_rate)
            .then_some(self.sample_rate);
        let scope = if self.cue_selected { "cue" } else { "song" };
        let cue = rate.and_then(|_| span(self.cue[0], self.cue[1]));
        let song = rate.and_then(|_| span(0, self.song_end));
        Some(Wire {
            version: 1,
            reference_revision: self.revision,
            selection: Selection {
                set_key: key(self.keys[0]),
                check_key: key(self.keys[1]),
                song_key: key(self.keys[2]),
                cue_key: key(self.keys[3]),
                role,
                label: label
                    .filter(|s| self.label_allowed && !s.is_empty())
                    .map(str::to_owned),
            },
            check_views,
            scope: Scope {
                kind: scope,
                scope_key: key(self.keys[4]),
                source_rate_hz: rate,
                cue,
                song,
                measure_state: match self.measure_state {
                    1 => "pending",
                    2 => "ready",
                    _ => "unavailable",
                },
            },
            r#loop: self
                .loop_known
                .then(|| {
                    Some(Loop {
                        loop_enabled: self.loop_enabled,
                        cue_key: key(self.keys[3])?,
                        scope: "cue",
                    })
                })
                .flatten(),
            follow_a: Follow {
                follow_a: self.follow_mode != 0,
                role: match self.follow_mode {
                    1 => "B",
                    2 => "C",
                    3 => "V",
                    _ => "none",
                },
                follow_offset_s: (matches!(self.follow_mode, 1 | 2)
                    && (-600.0..=600.0).contains(&self.follow_offset_s))
                .then(|| {
                    if self.follow_offset_s == 0.0 {
                        0.0
                    } else {
                        self.follow_offset_s
                    }
                }),
            },
            a_window: (1..=6000)
                .contains(&self.a_window_blocks)
                .then_some(AWindow {
                    a_window_blocks: self.a_window_blocks,
                    role,
                }),
        })
    }
}
impl WatchMetadata {
    pub fn observe_reference_state(&self, input: Option<ReferenceStateInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = !row.blind && !self.blind_barrier.load(super::Ordering::Acquire);
        let next = input.filter(|_| allowed).and_then(|p| {
            let revision = p.revision;
            let role = p.role;
            let selected = row
                .reference_lu
                .as_ref()
                .filter(|r| r.revision() == revision)?;
            let data = p.wire(Some(selected.label()), row.opened?)?;
            let json = serde_json::to_string(&data)
                .ok()
                .filter(|v| v.len() <= 2048)?;
            Some(Arc::new(Stamp {
                revision,
                role,
                at: Instant::now(),
                json,
            }))
        });
        if next.is_some() || row.reference_state.is_some() {
            Arc::make_mut(&mut row).reference_state = next;
        }
    }
}
pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    now: Instant,
    max: usize,
    local_b_only: bool,
) {
    let Some(p) = row
        .reference_state
        .as_ref()
        .filter(|p| !local_b_only || p.role == 1)
    else {
        return;
    };
    const KEY: &str = ",\"reference_state\":";
    if row
        .reference_lu
        .as_ref()
        .is_some_and(|lu| lu.revision() == p.revision)
        && now
            .checked_duration_since(p.at)
            .is_some_and(|age| age < Duration::from_millis(750))
        && wire.len() + KEY.len() + p.json.len() <= max
    {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&p.json);
        wire.push('}');
    }
}

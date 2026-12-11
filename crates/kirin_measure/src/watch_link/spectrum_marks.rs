//! Editor-owned Spectrum cursor and MARK projection. No request or saved state.
use super::{spectrum_compare::db, Metadata, WatchMetadata, WatchView};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

const FIELD_LIMIT: usize = 6_144;
const FRESH: Duration = Duration::from_millis(1500);

#[derive(Clone, Copy)]
pub struct SpectrumMarksInput<'a> {
    pub rate: u32,
    pub min_hz: f32,
    pub max_hz: f32,
    pub shape: bool,
    pub focus_hz: Option<f32>,
    pub trail: &'a [(i64, f32)],
    pub mark: Option<(i64, &'a [f32; 256], &'a [u8; 256])>,
}

#[derive(Serialize)]
struct Marks {
    version: u8,
    sample_rate_hz: u32,
    min_hz: f32,
    max_hz: f32,
    shape: bool,
    focus_trail: Option<Focus>,
    mark: Mark,
}
#[derive(Serialize)]
struct Focus {
    focus_hz: f32,
    observations: Vec<Point>,
}
#[derive(Serialize)]
struct Point {
    end_sample_exclusive: i64,
    db: Option<f64>,
}
#[derive(Serialize)]
struct Mark {
    have_mark: bool,
    end_sample_exclusive: Option<i64>,
    mark_db: Option<Vec<Option<f64>>>,
}
pub(super) struct StampedMarks {
    at: Instant,
    json: String,
}

fn prepare(input: SpectrumMarksInput<'_>) -> Option<Marks> {
    let exact = |end: i64| end.unsigned_abs() <= 9_007_199_254_740_991;
    if !(8000..=384_000).contains(&input.rate)
        || !(0.0..input.max_hz).contains(&input.min_hz)
        || !(input.min_hz..=input.rate as f32 * 0.5).contains(&input.max_hz)
        || input.trail.len() > 48
        || input.trail.iter().any(|&(end, _)| !exact(end))
        || input.trail.windows(2).any(|w| w[0].0 >= w[1].0)
    {
        return None;
    }
    let focus_trail = input
        .focus_hz
        .filter(|f| (input.min_hz..=input.max_hz).contains(f))
        .map(|focus_hz| Focus {
            focus_hz,
            observations: input
                .trail
                .iter()
                .map(|&(end, value)| Point {
                    end_sample_exclusive: end,
                    db: db(value),
                })
                .collect(),
        });
    let mark = if let Some((end, bins, valid)) = input.mark.filter(|mark| exact(mark.0)) {
        let bins: Vec<_> = bins
            .iter()
            .zip(valid)
            .map(|(&b, &v)| if v == 1 { db(b) } else { None })
            .collect();
        Mark {
            have_mark: true,
            end_sample_exclusive: Some(end),
            mark_db: Some(bins),
        }
    } else {
        Mark {
            have_mark: false,
            end_sample_exclusive: None,
            mark_db: None,
        }
    };
    Some(Marks {
        version: 1,
        sample_rate_hz: input.rate,
        min_hz: input.min_hz,
        max_hz: input.max_hz,
        shape: input.shape,
        focus_trail,
        mark,
    })
}

impl WatchMetadata {
    pub fn observe_spectrum_marks(&self, input: Option<SpectrumMarksInput<'_>>) {
        let payload = input
            .and_then(prepare)
            .and_then(|marks| serde_json::to_string(&marks).ok());
        if let Ok(mut current) = self.inner.lock() {
            let optional = payload.filter(|json| {
                json.len() <= FIELD_LIMIT
                    && current.opened.is_some()
                    && current.view.is_some_and(WatchView::is_frequency_delta)
                    && !current.blind
                    && !self.blind_barrier.load(super::Ordering::Acquire)
            });
            if current.spectrum_marks.is_none() && optional.is_none() {
                return;
            }
            Arc::make_mut(&mut current).spectrum_marks = optional.map(|json| {
                Arc::new(StampedMarks {
                    at: Instant::now(),
                    json,
                })
            });
        }
    }
}

pub(super) fn append(wire: &mut String, row: &Metadata, now: Instant, max: usize) {
    let Some(sample) = row.spectrum_marks.as_ref() else {
        return;
    };
    let Some(age) = now.checked_duration_since(sample.at) else {
        return;
    };
    const KEY: &str = ",\"spectrum_marks\":";
    if age < FRESH && wire.len() + KEY.len() + sample.json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&sample.json);
        wire.push('}');
    }
}

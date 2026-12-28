//! Cache three values only when the existing TIME matcher proves the same window.
use crate::meter_session::time_observation::{TimeRawPoint, TimeWirePoint, TIME_COMPARISON_TTL};
use std::{collections::VecDeque, time::Instant};

// The meter grid is 10 Hz. The bound also protects against malformed cadence.
const MAX_POINTS: usize = 64;

/// A later live point must not renew the original boundary selected by
/// the reader before it obtained the SOUND cache itself.
pub(super) fn both_current(selected: Option<&TimeRawPoint>, latest: Option<&TimeRawPoint>) -> bool {
    let now = Instant::now();
    [selected, latest].into_iter().all(|candidate| {
        candidate
            .and_then(|point| now.checked_duration_since(point.completed))
            .is_some_and(|age| age < TIME_COMPARISON_TTL)
    })
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SoundPairPoint {
    pub observed: u64,
    pub pre_lufs_m: f64,
    pub post_lufs_m: f64,
    pub delta_lu: f64,
}

#[derive(Default)]
pub(super) struct SoundPairHistory(VecDeque<SoundPairPoint>);

impl SoundPairHistory {
    pub(super) fn clear(&mut self) {
        self.0.clear();
    }

    pub(super) fn observe(
        &mut self,
        pre: TimeWirePoint,
        post: TimeWirePoint,
        admitted_delta: Option<f64>,
    ) {
        // An old receipt in the same admitted lineage is neither a new
        // trend point nor a withdrawal of its already newer observation.
        if self
            .0
            .back()
            .is_some_and(|last| post.observed <= last.observed)
        {
            return;
        }
        let (Some(a), Some(b), Some(delta)) = (pre.values[0], post.values[0], admitted_delta)
        else {
            // Do not bridge an unmeasured aperture.
            self.clear();
            return;
        };
        if !(a.is_finite() && b.is_finite() && delta.is_finite()) {
            self.clear();
            return;
        }
        if self.0.back().is_some_and(|last| {
            post.observed.saturating_sub(last.observed) > u64::from(post.span.sample_rate) / 6
        }) {
            self.clear();
        }
        let cutoff = post
            .observed
            .saturating_sub(6 * u64::from(post.span.sample_rate));
        while self.0.front().is_some_and(|p| p.observed <= cutoff) || self.0.len() >= MAX_POINTS {
            self.0.pop_front();
        }
        self.0.push_back(SoundPairPoint {
            observed: post.observed,
            pre_lufs_m: a,
            post_lufs_m: b,
            delta_lu: delta,
        });
    }

    pub(super) fn recent(
        &self,
        cutoff: u64,
        matched_cutoff: u64,
        rate: u32,
    ) -> Vec<SoundPairPoint> {
        let lower = cutoff.saturating_sub(6 * u64::from(rate));
        let upper = cutoff.min(matched_cutoff);
        self.0
            .iter()
            .copied()
            .filter(|p| p.observed > lower && p.observed <= upper)
            .collect()
    }
}

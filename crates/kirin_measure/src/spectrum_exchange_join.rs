#[path = "spectrum_exchange_lap.rs"]
mod lap;
use lap::LapPair;
#[path = "spectrum_exchange_handover.rs"]
mod handover;
pub(super) use handover::{spectrum_handover, SpectrumHandover};
use std::time::Instant;

use super::{
    PostSession, SpectrumCoordinator, SpectrumViewStatus, PRESENTATION_HOLD, WARMUP_LIMIT,
};
use crate::perceptual::{
    difference_post_minus_pre as perceptual_difference_post_minus_pre, PerceptualDifference,
};
use crate::spectrum::{difference_post_minus_pre, SpectrumDifference, SpectrumScope};
use crate::spectrum_runtime::{PerceptualHistory, SpectrumHistory};

#[cfg(test)]
#[path = "spectrum_exchange_batch_tests.rs"]
mod batch_tests;

#[cfg(test)]
pub(super) fn newest_exact_difference(
    post: &SpectrumHistory,
    pre: &SpectrumHistory,
) -> Option<SpectrumDifference> {
    post.frames().rev().find_map(|post_frame| {
        pre.matching_presentation_end(post_frame.presentation_end_samples)
            .and_then(|pre_frame| difference_post_minus_pre(post_frame, pre_frame))
    })
}

pub(super) fn exact_spectrum_differences(
    post: &SpectrumHistory,
    pre: &SpectrumHistory,
) -> Vec<SpectrumDifference> {
    exact_pairs(
        post.frames(),
        pre.frames(),
        |frame| frame.presentation_end_samples,
        difference_post_minus_pre,
    )
}

#[cfg(test)]
pub(super) fn newest_exact_perceptual_difference(
    post: &PerceptualHistory,
    pre: &PerceptualHistory,
) -> Option<PerceptualDifference> {
    post.frames().rev().find_map(|post_frame| {
        pre.matching_presentation_end(post_frame.presentation_end_samples)
            .and_then(|pre_frame| perceptual_difference_post_minus_pre(post_frame, pre_frame))
    })
}

pub(super) fn exact_perceptual_differences(
    post: &PerceptualHistory,
    pre: &PerceptualHistory,
) -> Vec<PerceptualDifference> {
    exact_pairs(
        post.frames(),
        pre.frames(),
        |frame| frame.presentation_end_samples,
        perceptual_difference_post_minus_pre,
    )
}

fn exact_pairs<'a, T: 'a, R>(
    post: impl DoubleEndedIterator<Item = &'a T>,
    pre: impl DoubleEndedIterator<Item = &'a T>,
    endpoint: impl Fn(&T) -> i64,
    difference: impl Fn(&T, &T) -> Option<R>,
) -> Vec<R> {
    // Each current run has strictly increasing, unique endpoint coordinates.
    // After passing a PRE endpoint it can never be an exact match later.
    let mut pre = current_run(pre, &endpoint).into_iter().peekable();
    current_run(post, &endpoint)
        .into_iter()
        .filter_map(|post| {
            let key = endpoint(post);
            while pre.peek().is_some_and(|point| endpoint(point) < key) {
                pre.next();
            }
            if pre.peek().is_some_and(|point| endpoint(point) == key) {
                difference(post, pre.next()?)
            } else {
                None
            }
        })
        .collect()
}

fn current_run<'a, T: 'a>(
    frames: impl DoubleEndedIterator<Item = &'a T>,
    endpoint: impl Fn(&T) -> i64,
) -> Vec<&'a T> {
    // Worker retention is acquisition-ordered and can span a backwards seek. Recover only
    // the newest run on EACH side, never reinsert an old high endpoint ahead of new facts.
    let mut result = Vec::new();
    let mut newer = None;
    for frame in frames.rev() {
        let end = endpoint(frame);
        if newer.is_some_and(|value| end > value) {
            break;
        }
        if newer == Some(end) {
            continue;
        }
        newer = Some(end);
        result.push(frame);
    }
    result.reverse();
    result
}

fn joined_status<T>(
    session: &PostSession,
    now: Instant,
    local: Option<&T>,
    remote: Option<&T>,
    local_has_data: impl Fn(&T) -> bool,
) -> SpectrumViewStatus {
    if (local.is_some_and(&local_has_data) && remote.is_some_and(local_has_data))
        || session
            .started_at
            .is_some_and(|started| now.duration_since(started) >= WARMUP_LIMIT)
    {
        SpectrumViewStatus::Unavailable
    } else {
        SpectrumViewStatus::WarmingUp
    }
}

impl SpectrumCoordinator {
    /// What a spectrum view with no exact frame says. A loop shorter than the LOW window never
    /// finishes a frame, and a host may renew its clock at every wrap. Longer unbroken audio ends
    /// that wait, so it stays a wait and the view can say what LOW needs.
    pub(super) fn spectrum_gap_status(&self) -> SpectrumViewStatus {
        if self.runtime.spectrum_scope() == SpectrumScope::Low
            && self.runtime.spectrum_window_short()
        {
            SpectrumViewStatus::WarmingUp
        } else {
            SpectrumViewStatus::Unavailable
        }
    }
}

/// Which side's newest endpoint has left the endpoint that was last presented. After a missed
/// read drops the lease, the same endpoint is exact again only if neither side moved or both did:
/// one side alone may have wrapped a loop and come back while the other is still the lap before.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct SidesSincePresented {
    observed: Option<LapPair>,
    presented_end_samples: i64,
    post_moved: bool,
    pre_moved: bool,
    presented_laps: (Option<u64>, Option<u64>),
}

fn same_lap_since_presented(
    session: &mut PostSession,
    latest: Option<(i64, i64)>,
    laps: (Option<u64>, Option<u64>),
) -> (bool, bool) {
    // The last admitted pair is a transport anchor, not a drawing lease.
    // Losing the displayed endpoint does not mint a fresh first occurrence.
    let Some(mut sides) = session.spectrum_wrap else {
        return (true, true);
    };
    let presented = sides.presented_end_samples;
    if let Some((post, pre)) = latest {
        sides.post_moved |= post != presented || laps.0 != sides.presented_laps.0;
        sides.pre_moved |= pre != presented || laps.1 != sides.presented_laps.1;
    }
    session.spectrum_wrap = Some(sides);
    let (post_lap_changed, pre_lap_changed) = (
        laps.0 != sides.presented_laps.0,
        laps.1 != sides.presented_laps.1,
    );
    // Motion to another endpoint in the same lap cannot account for an
    // independently proved wrap on the other side.
    let matching_lap_change = post_lap_changed == pre_lap_changed;
    (
        sides.post_moved == sides.pre_moved && matching_lap_change,
        matching_lap_change,
    )
}

/// A completed observation whose sender-local lap decreased has left the
/// old stream. Its first rebuilt FFT can already be on a positive lap.
/// Missing reads and normal advances are not resets.
fn spectrum_pair_stream_rebuilt(
    session: &PostSession,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
) -> bool {
    let Some(previous) = session.spectrum_wrap else {
        return false;
    };
    let Some((post, pre)) = local.zip(remote) else {
        return false;
    };
    if post.newest().is_none() || pre.newest().is_none() {
        return false;
    }
    if previous.observed.is_some_and(|prior| {
        LapPair::observe(post, pre).is_some_and(|current| current.origin_changed_from(prior))
    }) {
        return true;
    }
    let reset = |prior: Option<u64>, next: Option<u64>| {
        prior.zip(next).is_some_and(|(prior, next)| next < prior)
    };
    reset(previous.presented_laps.0, post.transport_lap())
        || reset(previous.presented_laps.1, pre.transport_lap())
}

fn joined_spectrum_status(
    coordinator: &SpectrumCoordinator,
    session: &PostSession,
    now: Instant,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
) -> SpectrumViewStatus {
    if coordinator.spectrum_gap_status() == SpectrumViewStatus::WarmingUp {
        return SpectrumViewStatus::WarmingUp;
    }
    joined_status(session, now, local, remote, |history| {
        history.newest().is_some()
    })
}

#[cfg(test)]
pub(super) fn store_joined_spectrum(
    coordinator: &SpectrumCoordinator,
    session: &mut PostSession,
    now: Instant,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
) {
    store_joined_spectrum_at_boundary(coordinator, session, now, local, remote, false);
}
pub(super) fn store_joined_spectrum_at_boundary(
    coordinator: &SpectrumCoordinator,
    session: &mut PostSession,
    now: Instant,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
    fresh_boundary: bool,
) {
    // A previous FULL aperture is lease-bound, not proof of a completed new lap.
    let live_lap = coordinator.runtime.spectrum_transport_lap();
    let full_aperture_retired = local.is_some_and(|history| {
        let Some((frame, lap)) = history.newest().zip(history.transport_lap()) else {
            return false;
        };
        let immediate_completion = lap.checked_add(1) == Some(live_lap)
            && session
                .post_spectrum_receipt
                .and_then(|read| read.window)
                .is_some_and(|window| {
                    window.valid
                        && window.end_samples == frame.presentation_end_samples
                        && now.saturating_duration_since(window.written_at) < PRESENTATION_HOLD
                });
        frame.scope == SpectrumScope::Full
            && live_lap > 0
            && lap != live_lap
            && !immediate_completion
    });
    if full_aperture_retired {
        if session
            .last_presented_at
            .is_some_and(|presented| now.saturating_duration_since(presented) < PRESENTATION_HOLD)
        {
            return;
        }
        session.last_presented_at = None;
        coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, None);
        return;
    }

    let latest = local
        .and_then(SpectrumHistory::newest)
        .zip(remote.and_then(SpectrumHistory::newest));
    let latest_endpoints =
        latest.map(|(post, pre)| (post.presentation_end_samples, pre.presentation_end_samples));
    let laps = (
        local.and_then(SpectrumHistory::transport_lap),
        remote.and_then(SpectrumHistory::transport_lap),
    );
    let observed = local
        .zip(remote)
        .and_then(|(post, pre)| LapPair::observe(post, pre));
    if latest.is_some()
        && observed.is_none()
        && remote.and_then(SpectrumHistory::lap_origin).is_some()
    {
        // A modern PRE cannot prove the POST's missing/saturated origin.
        // A frame can still supply local absolute, never a first exact pair.
        session.last_presented_at = None;
        coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, local);
        return;
    }
    if let Some(previous) = session.spectrum_wrap.and_then(|window| window.observed) {
        if !observed.is_some_and(|current| current.advances_equally_from(previous)) {
            // Keep the last proved anchor; advancing it would let alternating
            // one-sided lag be counted as synchronized.
            session.last_presented_at = None;
            coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, local);
            return;
        }
    }
    if session
        .spectrum_wrap
        .and_then(|window| window.observed)
        .is_none()
        && observed.is_some_and(LapPair::has_observed_wrap)
    {
        // At least one host stream has actually wrapped. Equal content
        // endpoints are not evidence for the first common occurrence.
        session.last_presented_at = None;
        coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, local);
        return;
    }
    let new_lap = session.spectrum_wrap.is_some_and(|previous| {
        let advanced = |old: Option<u64>, next: Option<u64>| {
            next.zip(old).is_some_and(|(next, old)| next > old)
        };
        // Each side owns its ordinal. An observed rise by both is required;
        // the wire also carries older sender-local tokens, not shared counts.
        advanced(previous.presented_laps.0, laps.0) && advanced(previous.presented_laps.1, laps.1)
    });
    let (same_lap, matching_lap_change) = same_lap_since_presented(session, latest_endpoints, laps);
    // Run the two-side lap fence first, even when the repeated endpoint will be skipped.
    // A revoked presentation lease must still follow the ordinary recovery path.
    if same_lap
        && !new_lap
        && session.last_presented_at.is_some()
        && latest.is_some_and(|(post, pre)| {
            session.last_presented_end_samples == Some(post.presentation_end_samples)
                && post.presentation_end_samples == pre.presentation_end_samples
                && post.compatible_with(pre)
        })
    {
        return;
    }
    // A worker can complete a short loop between reads and catch up past
    // the old endpoint. Exact, increasing coordinates are still different
    // takes when only one side's lap token changed.
    let differences = local
        .zip(remote)
        .filter(|_| {
            matching_lap_change
                && (new_lap
                    || session
                        .spectrum_wrap
                        .is_none_or(|previous| (laps.0, laps.1) == previous.presented_laps))
        })
        .map_or_else(Vec::new, |(post, pre)| {
            exact_spectrum_differences(post, pre)
        });
    if let Some(difference) = differences.last() {
        let endpoint = difference.presentation_end_samples;
        let exact_endpoint_is_current =
            latest_endpoints.is_some_and(|(post, pre)| post == endpoint && pre == endpoint);
        if new_lap || session.last_presented_end_samples != Some(endpoint) {
            let admitted_end = session.spectrum_wrap.map(|pair| pair.presented_end_samples);
            let moved_backwards = admitted_end.is_some_and(|previous| endpoint < previous);
            // PRE and POST workers do not have to publish the first frame of a new transport run
            // in the same 30 Hz exchange tick. Confirm the backwards boundary from each side's
            // newest verified endpoint, then restart at their newest exact intersection. Requiring
            // both newest endpoints to be identical can reject every valid lower frame forever
            // when the two workers remain one frame apart. A one-sided late result still cannot
            // cross this gate.
            let both_sides_moved_backwards = admitted_end
                .zip(latest_endpoints)
                .is_some_and(|(previous, (post, pre))| post < previous && pre < previous);
            if fresh_boundary
                || (new_lap && !moved_backwards)
                || (moved_backwards && both_sides_moved_backwards)
            {
                coordinator.store_spectrum_sequence(&differences, local, true);
            } else if !moved_backwards {
                coordinator.store_spectrum_sequence(&differences, local, false);
            } else {
                // Keep the prior exact fact only for the bounded presentation lease. If the
                // second side never crosses the boundary, normal unavailable handling below
                // remains authoritative instead of freezing the old frame indefinitely.
                if session
                    .last_presented_at
                    .is_some_and(|presented| now.duration_since(presented) < PRESENTATION_HOLD)
                {
                    return;
                }
                let status = joined_spectrum_status(coordinator, session, now, local, remote);
                coordinator.store_spectrum_view(status, None, local);
                return;
            }
            session.last_presented_at = Some(now);
            session.last_presented_end_samples = Some(endpoint);
            session.spectrum_wrap = Some(SidesSincePresented {
                presented_end_samples: endpoint,
                post_moved: false,
                pre_moved: false,
                presented_laps: laps,
                observed,
            });
            return;
        }
        let can_republish_same_endpoint = same_lap && laps.0.is_some() && laps.1.is_some();
        if exact_endpoint_is_current
            && same_lap
            && (can_republish_same_endpoint || session.last_presented_at.is_some())
        {
            if session.last_presented_at.is_none() {
                coordinator.store_spectrum_sequence(&differences, local, false);
                session.last_presented_at = Some(now);
                session.spectrum_wrap = Some(SidesSincePresented {
                    presented_end_samples: endpoint,
                    post_moved: false,
                    pre_moved: false,
                    presented_laps: laps,
                    observed,
                });
            }
            return;
        }
    }
    if session
        .last_presented_at
        .is_some_and(|presented| now.duration_since(presented) < PRESENTATION_HOLD)
    {
        return;
    }
    if !same_lap {
        // Retain the rollback boundary, not the expired display lease. The
        // same endpoint can become available once both sides prove movement.
        session.last_presented_at = None;
    }
    let status = joined_spectrum_status(coordinator, session, now, local, remote);
    coordinator.store_spectrum_view(status, None, local);
}

pub(super) fn store_joined_perceptual(
    coordinator: &SpectrumCoordinator,
    session: &mut PostSession,
    now: Instant,
    local: Option<&PerceptualHistory>,
    remote: Option<&PerceptualHistory>,
) {
    // If both sides still report the latest already presented exact point, verify only
    // that point. Rebuilding every retained SHARP difference cannot change this view.
    // Invalid newest data still falls through to the normal retained-history handling.
    if local
        .and_then(PerceptualHistory::newest)
        .zip(remote.and_then(PerceptualHistory::newest))
        .is_some_and(|(post, pre)| {
            session.last_presented_end_samples == Some(post.presentation_end_samples)
                && post.presentation_end_samples == pre.presentation_end_samples
                && post.compatible_with(pre)
        })
    {
        return;
    }
    let differences = local.zip(remote).map_or_else(Vec::new, |(post, pre)| {
        exact_perceptual_differences(post, pre)
    });
    if let Some(newest) = differences.last() {
        let endpoint = newest.presentation_end_samples;
        let exact_endpoint_is_current = local
            .and_then(|history| history.newest())
            .zip(remote.and_then(|history| history.newest()))
            .is_some_and(|(post, pre)| {
                post.presentation_end_samples == endpoint
                    && pre.presentation_end_samples == endpoint
            });
        if session.last_presented_end_samples != Some(endpoint) {
            coordinator.store_perceptual_view(SpectrumViewStatus::Active, &differences);
            session.last_presented_at = Some(now);
            session.last_presented_end_samples = Some(endpoint);
            return;
        }
        if exact_endpoint_is_current {
            return;
        }
    }
    if session
        .last_presented_at
        .is_some_and(|presented| now.duration_since(presented) < PRESENTATION_HOLD)
    {
        return;
    }
    let status = joined_status(session, now, local, remote, |history| {
        history.newest().is_some()
    });
    coordinator.store_perceptual_view(status, &[]);
}

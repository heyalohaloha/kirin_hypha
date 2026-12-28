#[path = "spectrum_exchange_lap.rs"]
mod lap;
pub(super) use lap::FirstLap;
use lap::LapPair;
#[path = "spectrum_exchange_handover.rs"]
mod handover;
#[cfg(test)]
pub(super) use handover::store_joined_spectrum;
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
#[path = "spectrum_exchange_exact_test_support.rs"]
mod exact_test_support;
#[cfg(test)]
pub(super) use exact_test_support::{newest_exact_difference, newest_exact_perceptual_difference};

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

pub(super) fn store_joined_spectrum_at_boundary(
    coordinator: &SpectrumCoordinator,
    session: &mut PostSession,
    now: Instant,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
    fresh_boundary: bool,
    stateful_token: (u64, u64),
) {
    let post_only = local.map(|history| (history, stateful_token));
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
        coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, post_only);
        return;
    }
    if let Some(previous) = session.spectrum_wrap.and_then(|window| window.observed) {
        if !observed.is_some_and(|current| current.advances_equally_from(previous)) {
            // Keep the last proved anchor; advancing it would let alternating one-sided lag be
            // counted as synchronized. A real short LOW window keeps its continuous-audio guidance.
            // Ends far apart: one side has wrapped and the other is about to. That is a wait.
            let wrapping = lap::ends_apart(latest_endpoints, coordinator.sample_rate);
            if wrapping && session.presented_within_hold(now) {
                return;
            }
            session.last_presented_at = None;
            let status = if wrapping {
                SpectrumViewStatus::WarmingUp
            } else {
                coordinator.spectrum_gap_status()
            };
            coordinator.store_spectrum_view(status, None, post_only);
            return;
        }
    }
    if session.spectrum_wrap.and_then(|w| w.observed).is_none()
        && observed.is_some_and(|current| {
            current.has_observed_wrap()
                && !current.first_pair_shares_a_pass(
                    &mut session.spectrum_first_lap,
                    (local, remote),
                    latest_endpoints,
                    coordinator.sample_rate,
                    now,
                    live_lap,
                )
        })
    {
        session.last_presented_at = None;
        coordinator.store_spectrum_view(SpectrumViewStatus::WarmingUp, None, post_only);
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
    // Fence repeated endpoints too: an expired lease follows ordinary recovery.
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
    // Equal endpoints may belong to different laps; fence one-sided wraps.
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
            // Confirm both newest endpoints crossed the boundary; publish their exact intersection.
            let both_sides_moved_backwards = admitted_end
                .zip(latest_endpoints)
                .is_some_and(|(previous, (post, pre))| post < previous && pre < previous);
            let reset = fresh_boundary
                || (new_lap && !moved_backwards)
                || (moved_backwards && both_sides_moved_backwards);
            if reset || !moved_backwards {
                if !coordinator.store_paired_spectrum_sequence(
                    &differences,
                    local,
                    reset,
                    (stateful_token, session.authority_revision),
                ) {
                    return;
                }
            } else {
                // Retain a prior exact value only on its bounded lease.
                if session
                    .last_presented_at
                    .is_some_and(|presented| now.duration_since(presented) < PRESENTATION_HOLD)
                {
                    return;
                }
                let status = joined_spectrum_status(coordinator, session, now, local, remote);
                coordinator.store_spectrum_view(status, None, post_only);
                return;
            }
            session.last_presented_at = Some(now);
            session.last_presented_end_samples = Some(endpoint);
            session.spectrum_first_lap = None;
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
                if !coordinator.store_paired_spectrum_sequence(
                    &differences,
                    local,
                    false,
                    (stateful_token, session.authority_revision),
                ) {
                    return;
                }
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
        // Keep the rollback boundary, not the expired display lease.
        session.last_presented_at = None;
    }
    let status = joined_spectrum_status(coordinator, session, now, local, remote);
    coordinator.store_spectrum_view(status, None, post_only);
}
pub(super) fn store_joined_perceptual(
    coordinator: &SpectrumCoordinator,
    session: &mut PostSession,
    now: Instant,
    local: Option<&PerceptualHistory>,
    remote: Option<&PerceptualHistory>,
    observed_token: (u64, u64),
) {
    // Repeated exact points cannot change the view; invalid newest data uses normal retention.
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
            if coordinator.store_paired_perceptual_view(
                SpectrumViewStatus::Active,
                &differences,
                (observed_token, session.authority_revision),
            ) {
                session.last_presented_at = Some(now);
                session.last_presented_end_samples = Some(endpoint);
            }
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
    coordinator.store_paired_perceptual_view(
        status,
        &[],
        (observed_token, session.authority_revision),
    );
}

#pragma once

#include "kirin_hypha_ffi.h"
#include <cstddef>
#include <algorithm>
#include <cmath>
#include <functional>
#include <tuple>
#include <type_traits>

namespace hypha::observation_equality
{
// Compare facts, not ABI padding. Repeated unavailable NaNs are unchanged; integer clocks
// retain all 64 bits. Any ABI extension must explicitly extend these semantic comparisons.
static_assert (sizeof (KirinMeasureResult) == 416 && sizeof (KirinWatchDisplay) == 832);
static_assert (sizeof (KirinMeterSession) == 2456 && sizeof (KirinDelta) == 224);
static_assert (sizeof (KirinObservatoryFrame) == 2720 && sizeof (KirinMeterHistoryEntry) == 248);
static_assert (offsetof (KirinMeterHistoryEntry, measurement_epoch) == 0);
// The moving parts of B-958's widening, asserted where a header/shell mismatch is a compile error.
// A stale *library* slips past this, which is what kirin_hypha_abi_contract is for.
static_assert (alignof (KirinMeterSession) == 8);
static_assert (offsetof (KirinMeterSession, channels) == 88);
static_assert (offsetof (KirinMeterSession, sample_peak_dbfs) == 112);
static_assert (offsetof (KirinMeterSession, channel_positions) == 1808);
static_assert (offsetof (KirinMeterSession, measurement_epoch) == 1832);
static_assert (offsetof (KirinMeterSession, song_psr) == 1840);
static_assert (offsetof (KirinMeterSession, tail_clip_events) == 1848);
static_assert (offsetof (KirinMeterSession, run_extras) == 1976);
static_assert (sizeof (KirinMeterRunExtra) == 80);

inline bool field (const KirinMeterRunExtra& a, const KirinMeterRunExtra& b) noexcept
{
    return a.run_id == b.run_id
        && (std::equal_to<double> {} (a.true_peak_dbtp, b.true_peak_dbtp)
            || (std::isnan (a.true_peak_dbtp) && std::isnan (b.true_peak_dbtp)))
        && std::equal (std::begin (a.clip_events), std::end (a.clip_events), std::begin (b.clip_events));
}

template <typename T> bool field (const T& a, const T& b) noexcept
{
    if constexpr (std::is_floating_point_v<T>)
        return std::equal_to<T> {} (a, b) || (std::isnan (a) && std::isnan (b));
    else if constexpr (std::is_array_v<T>)
        return std::equal (std::begin (a), std::end (a), std::begin (b),
                           [] (const auto& x, const auto& y) { return field (x, y); });
    else
        return a == b;
}

template <typename Tuple, size_t... I>
bool fields (const Tuple& a, const Tuple& b, std::index_sequence<I...>) noexcept
{
    return (field (std::get<I> (a), std::get<I> (b)) && ...);
}

template <typename Tuple> bool fields (const Tuple& a, const Tuple& b) noexcept
{
    return fields (a, b, std::make_index_sequence<std::tuple_size_v<Tuple>> {});
}

inline auto key (const KirinMeasureResult& v) noexcept
{
    return std::tie (v.lufs_m, v.true_peak, v.crest, v.psr, v.n_prime_total, v.sharpness,
        v.psb_low, v.psb_mid, v.psb_high, v.n_prime, v.psb_bark, v.tp_session_max,
        v.dropped_samples, v.lufs_s);
}
inline auto key (const KirinDelta& v) noexcept
{
    return std::tie (v.mode, v.lufs, v.true_peak, v.crest, v.psr, v.n_prime_total,
                     v.sharpness, v.lufs_s, v.psb_bark);
}
inline auto key (const KirinMeterSession& v) noexcept
{
    return std::tie (v.generation, v.active_frames, v.observed_frames, v.sample_rate, v.state,
        v.lufs_m, v.lufs_s, v.lufs_i, v.lra, v.true_peak, v.max_true_peak, v.plr,
        v.channels, v.balance_state, v.sample_peak_dbfs, v.sample_peak_hold_dbfs,
        v.channel_true_peak_dbtp, v.channel_max_true_peak_dbtp,
        v.channel_clip_latched, v.clip_events,
        v.balance_db, v.correlation, v.field_size, v.field_observation_count,
        v.field_density, v.max_lufs_m, v.channel_vu_dbfs,
        v.channel_instant_true_peak_dbtp,
        v.mono_sum_band_count, v.mono_sum_approximate_below_hz, v.mono_sum_db,
        v.channel_positions, v.layout_id, v.measurement_epoch, v.song_psr,
        v.tail_clip_events, v.run_extras);
}
inline auto key (const KirinMeterHistoryRange& v) noexcept
{
    return std::tie (v.min, v.max, v.mean);
}
template <typename T> bool same (const T& a, const T& b) noexcept
{
    return fields (key (a), key (b));
}
inline bool same (const KirinWatchDisplay& a, const KirinWatchDisplay& b) noexcept
{
    return same (a.current, b.current) && same (a.maximum, b.maximum);
}
inline bool same (const KirinRecordDisplay& a, const KirinRecordDisplay& b) noexcept
{
    return fields (std::tie (a.phase, a.generation, a.has_measure, a.has_session,
                            a.has_delta, a.pair_matches_current),
                   std::tie (b.phase, b.generation, b.has_measure, b.has_session,
                            b.has_delta, b.pair_matches_current))
        && (! a.has_measure || same (a.measure, b.measure))
        && (! a.has_session || fields (
            std::tie (a.session.lufs_i, a.session.lra, a.session.max_true_peak),
            std::tie (b.session.lufs_i, b.session.lra, b.session.max_true_peak)))
        && (! a.has_delta || same (a.delta, b.delta));
}
inline bool same (const KirinObservatoryFrame& a, const KirinObservatoryFrame& b) noexcept
{
    return fields (std::tie (a.version, a.signal_state, a.lra_state, a.delta_available,
                            a.comparison_state, a.lra_elapsed_seconds, a.comparison_reason,
                            a.meter_stalled, a.record_first_pass_only,
                            a.comparison_generation, a.comparison_identity),
                   std::tie (b.version, b.signal_state, b.lra_state, b.delta_available,
                            b.comparison_state, b.lra_elapsed_seconds, b.comparison_reason,
                            b.meter_stalled, b.record_first_pass_only,
                            b.comparison_generation, b.comparison_identity))
        && same (a.meter, b.meter) && same (a.delta, b.delta);
}
inline bool same (const KirinMeterHistoryEntry& a, const KirinMeterHistoryEntry& b) noexcept
{
    return fields (std::tie (a.measurement_epoch,
                            a.generation, a.run_id, a.first_observed_frames, a.last_observed_frames,
                            a.first_timeline_endpoint_samples, a.last_timeline_endpoint_samples,
                            a.observation_count, a.resolution, a.clip_event_count),
                   std::tie (b.measurement_epoch,
                            b.generation, b.run_id, b.first_observed_frames, b.last_observed_frames,
                            b.first_timeline_endpoint_samples, b.last_timeline_endpoint_samples,
                            b.observation_count, b.resolution, b.clip_event_count))
        && same (a.lufs_m, b.lufs_m) && same (a.lufs_s, b.lufs_s)
        && same (a.true_peak, b.true_peak) && same (a.correlation, b.correlation)
        && same (a.psr, b.psr);
}
}

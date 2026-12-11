#pragma once
#include "HyphaLuReferenceFacts.h"
#include "kirin_hypha_display_ffi.h"
#include <cmath>
#include <cstdint>

namespace hypha::watch_reference_lu_detail
{
inline KirinWatchReferenceLuDetailV1 capture (const reference_audition::Snapshot& runtime,
    const lu_needle::Facts& current, uint64_t revision, lu_needle::Window window)
{
    using namespace lu_needle;
    KirinWatchReferenceLuDetailV1 out {};
    out.follow_sample = -1;
    out.zero_lufs = current.zeroLufs;
    out.revision = revision;
    out.window = static_cast<uint8_t> (window);
    out.band[0] = current.band.lowLufs; out.band[1] = current.band.medianLufs; out.band[2] = current.band.highLufs;
    out.follow[0] = out.follow[1] = lu_needle::nan;
    const auto* role = zeroRole (runtime);
    if (role == nullptr || current.zero != Zero::ready) return out;
    out.role = role == runtime.referenceSelection.get() ? 1u : 2u;
    out.zero_scope = role->cueLevelAvailable && std::isfinite (role->cueIntegratedLoudness) ? 1u : 2u;
    if (! runtime.followA || ! role->followA || ! role->transportPositionValid || ! role->detailedMeasurement
        || runtime.blindPhase != reference_audition::BlindPhase::inactive
        || role->blindPhase != reference_audition::BlindPhase::inactive) return out;
    const auto rate = role->detailedMeasurement->audio.sampleRateHz;
    const auto position = std::floor (role->followPositionSeconds * static_cast<double> (rate));
    if (!(rate >= 8000 && rate <= 384000 && position >= 0.0 && position < 9007199254740992.0)) return out;
    out.follow_rate = static_cast<uint32_t> (rate);
    out.follow_sample = static_cast<int64_t> (position);
    const auto& measure = *role->detailedMeasurement;
    out.follow[0] = samePlaceLufs (measure, "lufs_m_millilu", role->followPositionSeconds) + current.playedOffsetLu;
    out.follow[1] = samePlaceLufs (measure, "lufs_s_millilu", role->followPositionSeconds) + current.playedOffsetLu;
    return out;
}
}

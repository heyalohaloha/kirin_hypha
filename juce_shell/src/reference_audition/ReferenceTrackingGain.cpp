#include "ReferenceTrackingGain.h"
#include "ReferencePeakCeiling.h"
#include "ReferenceVisualTimeline.h"

#include "ReferenceDeepestAttenuation.h"

#include <cmath>

namespace hypha::reference_audition
{
double referenceGainHeadroomDb (double sourcePeakDbtp, double aPeakDbtp, bool converted) noexcept
{
    if (! std::isfinite (sourcePeakDbtp)) return 0.0;
    const auto ceiling = referencePeakCeiling(sourcePeakDbtp,aPeakDbtp,converted);
    return std::max (0.0, ceiling - sourcePeakDbtp);
}

bool referenceGainExceedsCeiling (double requiredGainDb, double sourcePeakDbtp, double aPeakDbtp,
                                  double heldAttenuationDb, bool converted) noexcept
{
    const auto held = std::isfinite (heldAttenuationDb) ? std::min (0.0, heldAttenuationDb) : 0.0;
    const auto effective = requiredGainDb + held;
    if (! (effective > 0.0)) return false;
    return referenceGainHeadroomDb (sourcePeakDbtp, std::isfinite (aPeakDbtp) ? aPeakDbtp + held : aPeakDbtp, converted)
        + 1.0e-9 < effective;
}

double referencePeakShortfallDb (double requiredGainDb, double sourcePeakDbtp, double aPeakDbtp,
                                 double heldAttenuationDb, bool converted) noexcept
{
    if (! referenceGainExceedsCeiling (requiredGainDb, sourcePeakDbtp, aPeakDbtp, heldAttenuationDb, converted)) return 0.0;
    const auto held = std::isfinite (heldAttenuationDb) ? std::min (0.0, heldAttenuationDb) : 0.0;
    return requiredGainDb + held
        - referenceGainHeadroomDb (sourcePeakDbtp, std::isfinite (aPeakDbtp) ? aPeakDbtp + held : aPeakDbtp, converted);
}

double referenceAttenuationToMatch (double requiredGainDb) noexcept
{
    // Deeper than A may go: no offer. The song stays below A, and the page says by how much.
    return std::isfinite (requiredGainDb) && requiredGainDb > 0.0 && -requiredGainDb >= deepestAttenuationDb ? -requiredGainDb : 0.0;
}

TrackingStep trackingStep (double requiredGainDb, double currentGainDb, double sourcePeakDbtp, double aPeakDbtp,
                           double anchorGainDb, double heldAttenuationDb, bool converted) noexcept
{
    if (! std::isfinite (requiredGainDb) || requiredGainDb < -100.0 || requiredGainDb > 100.0 || ! std::isfinite (currentGainDb))
        return {};
    const auto held = std::isfinite (heldAttenuationDb) ? std::min (0.0, heldAttenuationDb) : 0.0;
    const auto ceilingGain = referenceGainHeadroomDb (sourcePeakDbtp, std::isfinite (aPeakDbtp) ? aPeakDbtp + held : aPeakDbtp, converted) - held;
    const auto ranged = std::isfinite (anchorGainDb)
        ? std::clamp (requiredGainDb, anchorGainDb - trackingRangeDb, anchorGainDb + trackingRangeDb) : requiredGainDb;
    // ceiling を守るためなら MATCH の幅より下げる。許容差の内側でも ceiling の上には残さない。
    const auto target = std::min (ranged, ceilingGain);
    // 許容差は ceiling で切り詰める前の要求で判定し、到達後は同じ ramp を繰り返さない。
    const bool move = currentGainDb > ceilingGain + 1.0e-9 || std::abs (target - currentGainDb) >= trackingToleranceDb
        || (ranged >= ceilingGain && currentGainDb < ceilingGain && requiredGainDb - currentGainDb >= trackingToleranceDb);
    const auto applied = move ? target : currentGainDb;
    const auto peakShortfall = referencePeakShortfallDb (requiredGainDb, sourcePeakDbtp, aPeakDbtp, held, converted);
    const auto shortfall = peakShortfall > 0.0 && ranged >= ceilingGain ? requiredGainDb - applied : peakShortfall;
    const auto rangeShortfall = std::abs (ranged - requiredGainDb) > 1.0e-9 && ranged <= ceilingGain
        ? requiredGainDb - applied : 0.0;
    return { move ? TrackingAction::move : TrackingAction::keep, applied, shortfall, rangeShortfall };
}

PairedWindowLoudness pairedWindowLoudness (const std::vector<KirinMeterHistoryEntry>& history,
                                           const VisualBinding& binding, int windowBlocks)
{
    PairedWindowLoudness result;
    if (history.empty() || windowBlocks <= 0 || ! binding.aligned || binding.source == nullptr
        || binding.overview == nullptr || ! binding.overview->loudness)
        return result;
    const auto& timeline = *binding.overview->loudness;
    const auto series = timeline.series.find ("lufs_m_millilu");
    const auto sourceRate = binding.source->audio.sampleRateHz;
    if (series == timeline.series.end() || timeline.hopSamples <= 0 || sourceRate <= 0 || binding.hostRate <= 0)
        return result;
    std::vector<double> aValues, referenceValues;
    const auto& last = history.back();
    int walked = 0;
    for (auto it = history.rbegin(); it != history.rend() && walked < windowBlocks; ++it, ++walked)
    {
        // 測定区間が変わったところより前は使わない（ReferenceLiveWindowLoudness と同じ）。
        if (it->measurement_epoch != last.measurement_epoch || it->run_id != last.run_id
            || it->resolution != KIRIN_METER_HISTORY_10_HZ || it->observation_count == 0)
            break;
        std::int64_t mapped = -1;
        if (it->last_timeline_endpoint_samples == std::numeric_limits<std::int64_t>::min()
            || ! binding.mapPosition (it->last_timeline_endpoint_samples, mapped) || mapped < 0)
            continue;
        // 試聴の位置（host のサンプルレート）→ V のサンプルレートの位置 → そこで終わるブロック。
        const auto sourceSample = static_cast<std::int64_t> (
            static_cast<long double> (mapped) * sourceRate / binding.hostRate);
        const auto index = sourceSample / timeline.hopSamples - 1;
        if (index < 0 || index >= static_cast<std::int64_t> (series->second.size())) continue;
        const auto& value = series->second[static_cast<std::size_t> (index)];
        if (! value) continue;
        aValues.push_back (it->lufs_m.mean);
        referenceValues.push_back (static_cast<double> (*value) / 1000.0);
    }
    result.pairs = static_cast<int> (aValues.size());
    result.a = gatedWindowLoudness (aValues);
    result.reference = gatedWindowLoudness (referenceValues);
    return result;
}
}

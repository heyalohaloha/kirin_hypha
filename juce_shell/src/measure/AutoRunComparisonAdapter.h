#pragma once
#include "AutoRunComparison.h"
#include "AutoRunComparisonProvenance.h"
#include "../signal/ProductSignalTypes.h"

namespace hypha::measure_face::auto_comparison
{
inline Run capture (const AutoSnapshot& snapshot);
inline ReadOnlyRun captureObservedForComparison (const AutoSnapshot& snapshot, std::uint64_t sameEditorPair)
{
    auto measured = capture (snapshot);
    if (! measured.id || ! sameEditorPair) return {};
    const auto logical = measured.id;
    // This live reader sees the logical list and accepted receipts. It does not
    // claim v64 serialized previous episodes or accept a backup path.
    return { std::move (measured), { Source::ordinaryObserved, sameEditorPair, logical, false, false, {} } };
}
inline Run capture (const AutoSnapshot& snapshot)
{
    Run out;
    if (snapshot.stage != SessionStage::complete || ! snapshot.fileToken || ! snapshot.run
        || snapshot.run != snapshot.autoObservedRun) return out;
    out.id = snapshot.run;
    out.completed = true;
    for (const auto& p : snapshot.points)
    {
        const auto& s = p.selection;
        if (s.origin.run != out.id || ! s.locked || s.edited || s.segments.size() != 1 || s.focus != 0) continue;
        Category category;
        Unit unit;
        switch (s.recipeCode)
        {
            case 10: category = Category::delay; unit = Unit::samples; break;
            case 11: category = Category::amplitude; unit = Unit::dB; break;
            case 12: category = Category::dynamics; unit = Unit::dB; break;
            default: continue; // not enough basis to compare these scalars in this view
        }
        const auto& seg = s.segments.front();
        // 10 is only material here when ProductAutoRows actually retained its
        // measured loopback point. Stereo and harmonic charts need typed bins.
        if ((s.recipeCode == 11 || s.recipeCode == 12) && seg.wave != Wave::sine) continue;
        const Condition condition { s.host.toStdString(), s.format.toStdString(), s.sampleRate, s.buffer, s.calibration };
        if (out.ordinary.empty()) out.condition = condition;
        else if (!(out.condition == condition)) return {};
        const auto pre = s.recipeCode == 12 && p.measuredInput && std::isfinite (*p.measuredInput)
            ? p.measuredInput : std::nullopt;
        const Key key { s.recipeCode, 0u, s.repeats, seg.channel.toStdString(),
            category, unit, seg.hz, seg.peakDbfs, seg.frames, static_cast<unsigned> (seg.wave), pre };
        const bool recorded = p.selectable() && ! p.varying && p.trial;
        out.ordinary.push_back ({ key, s.origin.ordinal, p.trial,
                                  recorded ? std::optional<double> (p.delta) : std::nullopt });
    }
    if (out.ordinary.empty()) return {};
    return out;
}
}

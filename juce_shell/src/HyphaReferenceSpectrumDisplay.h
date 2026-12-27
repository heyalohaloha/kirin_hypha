#pragma once

#include "HyphaDisplayNumber.h"
#include "HyphaLanguage.h"
#include "HyphaReferenceAComparison.h"
#include "HyphaReferenceComponent.h"
#include "reference_audition/ReferenceBlauertBands.h"

#include <algorithm>

namespace hypha::reference_ui
{
inline bool limitedReference (std::int64_t rate) noexcept { return rate > 0 && rate < 40000; }

inline double referenceUpperHz (std::int64_t rate) noexcept
{
    return limitedReference (rate) ? std::nextafter (static_cast<double> (rate) * 0.5, 0.0) : 20000.0;
}

inline juce::String referenceLimitLegend (std::int64_t rate)
{
    if (! limitedReference (rate)) return {};
    auto khz = display_number::fixedAscii (static_cast<double> (rate) / 2000.0, 3);
    return i18n::tr ("Reference up to %1 kHz").replace ("%1", khz.trimCharactersAtEnd ("0").trimCharactersAtEnd ("."));
}

// Only the display copy is clipped. The same centres serve ONE, ALL, the range and the pointer.
inline void setSongBands (SongFact& fact, const std::vector<double>& centers, const std::vector<float>& levels,
                          std::int64_t rate)
{
    fact.sampleRateHz = rate;
    fact.centersHz.clear();
    fact.medianDb.clear();
    if (centers.size() != levels.size() || ! reference_audition::blauertBandsAligned (centers, centers)) return;
    const auto end = limitedReference (rate) ? std::upper_bound (centers.begin(), centers.end(), referenceUpperHz (rate))
                                             : centers.end();
    fact.centersHz.assign (centers.begin(), end);
    fact.medianDb.assign (levels.begin(), levels.begin() + (end - centers.begin()));
}

// On different logarithmic grids, even the same index usually denotes two different frequencies.
// Name the first common centre explicitly. Never subtract the two interpolated pointer values.
inline juce::String commonBandReading (const reference_audition::KirinSpectrumWindow& a,
                                       const std::vector<double>& centers, const std::vector<float>& levels,
                                       double gain, char role, double upper = 20000.0)
{
    if (centers.size() != levels.size() || a.centersHz.size() != a.medianDb.size()) return {};
    for (size_t i = 0, j = 0; i < a.centersHz.size() && j < centers.size();)
    {
        const auto hz = a.centersHz[i];
        if (hz < centers[j]) { ++i; continue; }
        if (hz > centers[j]) { ++j; continue; }
        if (hz >= 20.0 && hz <= upper && std::isfinite (centers[j]))
        {
            if (! std::isfinite (gain)) return {};
            const auto value = compareA ({ a.medianDb[i], levels[j] + gain }, 1, " dB", AWords::level, role);
            if (value.shown()) return display_number::fixedAscii (hz, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                + " Hz  " + i18n::tr (value.text);
        }
        ++i;
        ++j;
    }
    return i18n::tr ("Difference --- (no shared bands)");
}
}

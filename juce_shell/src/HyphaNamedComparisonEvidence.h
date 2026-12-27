#pragma once
#include "HyphaUnconfirmedTransportNotice.h"
#include <cmath>

namespace hypha::live_compare_ui
{
// A bound choice, a retained gain, an accepted position and fresh paired PCM are distinct.
enum class NamedComparisonEvidence { none, transportUnknown, stopped, awaitingPassage };

constexpr NamedComparisonEvidence namedComparisonEvidence (bool applicable, DisplayTransport transport,
    bool stableRun, bool acceptedTiming, bool preparing, bool heldMatch, bool awaitingGainReceipt) noexcept
{
    if (! applicable || transport == DisplayTransport::offline) return NamedComparisonEvidence::none;
    if (! stableRun || transport == DisplayTransport::unknown) return NamedComparisonEvidence::transportUnknown;
    if (transport == DisplayTransport::stopped) return NamedComparisonEvidence::stopped;
    if (! acceptedTiming || preparing || heldMatch || awaitingGainReceipt) return NamedComparisonEvidence::awaitingPassage;
    return NamedComparisonEvidence::none; // normal help, not a claim that MATCH was newly measured
}

constexpr const char* namedComparisonEvidenceNotice (NamedComparisonEvidence evidence) noexcept
{
    switch (evidence)
    {
        case NamedComparisonEvidence::transportUnknown: return "Comparison: DAW playback status is unconfirmed";
        case NamedComparisonEvidence::stopped: return "Comparison: the DAW reports playback stopped";
        case NamedComparisonEvidence::awaitingPassage: return "Comparison: the current passage is not yet confirmed";
        case NamedComparisonEvidence::none: return nullptr;
    }
    return nullptr;
}

inline bool hasMeasuredMatchDetail (bool success, bool generationBound, bool pairedWindowBound,
                                   double measuredSeconds) noexcept
{
    return success && generationBound && pairedWindowBound && std::isfinite (measuredSeconds) && measuredSeconds > 0.0;
}
}

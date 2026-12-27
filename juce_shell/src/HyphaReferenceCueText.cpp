#include "HyphaDisplayNumber.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaDisplayDecimal.h"
#include "HyphaReferenceComponent.h"

#include <cmath>
#include <limits>

namespace hypha::reference_ui
{
bool songSupported (const State& state) noexcept
{
    if (state.viewBindings.empty() || state.listeningChecks.count (state.checkId.upToFirstOccurrenceOf ("/", false, false)) > 0)
        return false;
    for (const auto& binding : state.viewBindings)
        if (binding != "spectrum_full" && binding != "spectrum_low") return false;
    return true;
}

juce::String cuePartLegend (const char* side, reference_audition::CuePart part, double startSeconds, double endSeconds, bool range)
{
    using reference_audition::CuePart;
    const auto times = range && std::isfinite (startSeconds) && std::isfinite (endSeconds)
                         && startSeconds >= 0.0 && endSeconds > startSeconds
                         && endSeconds <= static_cast<double> (std::numeric_limits<int>::max())
        ? " " + referenceCueClock (startSeconds) + "-" + referenceCueClock (endSeconds) : juce::String();
    const juce::String name { side };
    switch (part)
    {
        case CuePart::whole: return name + " WHOLE";
        case CuePart::chorus: return name + " CHORUS" + times;
        case CuePart::loudest: return name + " LOUDEST 30 s" + times;
        case CuePart::cue: case CuePart::unknown: break;
    }
    return name + " CUE" + times;
}

juce::String followOffsetText (double seconds)
{
    const auto value = std::abs (seconds) < 0.005 ? 0.0 : seconds;
    if (! std::isfinite (value)) return juce::String::fromUTF8 (u8"—");
    const auto rounded = hypha::display_decimal::rounded (value, 2);
    return (rounded > 0.0 ? "+" : "") + hypha::display_number::fixedAscii (rounded, 2) + " s";
}

juce::String playingSection (const State& state)
{
    using reference_audition::CuePart;
    // The runtime withholds this ID while the audio callback is changing B.
    // A requested song is not a proven playback section during that interval.
    if (state.audibleComparisonSlot == 3 && state.audibleSongId.isEmpty()) return {};
    if (state.followA && (state.audibleComparisonSlot == 2 || state.audibleComparisonSlot == 3))
        return juce::String (roleLetter (state.audibleComparisonSlot)) + " FOLLOW A"
            + (std::abs (state.audibleFollowOffsetSeconds) < 0.005 ? juce::String() : " " + followOffsetText (state.audibleFollowOffsetSeconds));
    const auto section = [] (const char* side, CuePart part, double start, double end, bool wraps)
    {
        if (part == CuePart::unknown && ! (std::isfinite (start) && std::isfinite (end) && end > start)) return juce::String();
        return cuePartLegend (side, part, start, end, true) + (wraps ? " LOOP" : "");
    };
    if (state.audibleComparisonSlot == 2)  // 曲全体の値で比べていても、鳴らしているのは Cue
        return section ("C", state.cuePart,
                        state.cueStartSeconds, state.cueEndSeconds, state.cueLoops);
    if (state.audibleComparisonSlot != 3) return {};
    for (size_t index = 0; index < state.songFacts.size() && index < state.songs.size(); ++index)
        if (state.songs[index].id == state.audibleSongId)
        {
            const auto& fact = state.songFacts[index];
            return section ("B", fact.part, fact.partStartSeconds, fact.partEndSeconds, state.referenceWraps);
        }
    return {};
}
}

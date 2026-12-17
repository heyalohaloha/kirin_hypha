#pragma once
#include <juce_core/juce_core.h>

namespace hypha::pair_labels
{
inline constexpr auto prefix = "PRE  ";
inline constexpr auto unpaired = "NO PRE";
inline constexpr auto choose = "Choose PRE";
inline constexpr auto locked = "Locked during playback";
inline constexpr auto changed = "PRE changed";
inline constexpr auto checkTrack = "Check the PRE track before connecting"; // REAPER manual-choice candidate
inline constexpr auto candidatePrefix = "+ ";
inline constexpr auto candidateShort = "+ PRE"; // a candidate whose name does not fit the badge
inline constexpr auto menuPrefix = "PRE: ";
inline constexpr auto candidateHelp = u8"Click to connect\n▼ All PREs";
inline juce::String candidateLabel (const juce::String& name, const juce::String& id)
{ juce::ignoreUnused (id); return juce::String (candidatePrefix) + (name.isNotEmpty() ? name : juce::String ("PRE")); }
inline juce::String candidateTooltip (const juce::String& name, const juce::String& id)
{ return (name.isNotEmpty() ? name + " / " : juce::String()) + id + "\n" + juce::String::fromUTF8 (candidateHelp); }
inline juce::String shortTooltip (const juce::String& name, const juce::String& id)
{ return (name.isNotEmpty() ? name + " / " : juce::String()) + id + "\n" + choose; }
template<class Candidate>
juce::String displayName (const Candidate& candidate)
{
    auto label = candidate.hostName;
    if (candidate.chainPosition >= 0)
        label += (label.isNotEmpty() ? " / " : "")
            + juce::String ("FX ") + juce::String (candidate.chainPosition + 1);
    if (candidate.hasName && candidate.name.isNotEmpty() && candidate.name != candidate.hostName)
        label += (label.isNotEmpty() ? " / " : "") + candidate.name;
    return label;
}
template<class Candidates, class Candidate>
juce::String menuLabel (const Candidates& candidates, const Candidate& candidate)
{
    auto label = displayName (candidate);
    int equal = 0, shownNumber = 0;
    for (const auto& other : candidates)
        if (displayName (other) == label)
        {
            ++equal;
            if (other.instanceId == candidate.instanceId) shownNumber = equal;
        }
    if (label.isEmpty()) label = "Unnamed candidate";
    // A list number only; it is not the DAW insert position.
    if (equal > 1 && shownNumber > 0) label += " (#" + juce::String (shownNumber) + ")";
    return label;
}
// Another POST's saved pair names this PRE, by identity or, for an older record, by its name.
template<class Candidate, class Claims>
bool claimedByOtherPost (const Candidate& candidate, const juce::String& ownInstanceId, const Claims& claims)
{
    for (const auto& claim : claims)
        if (claim.instanceId != ownInstanceId
            && ((claim.hasPairedPreInstanceId && claim.pairedPreInstanceId == candidate.instanceId)
                || (! claim.hasPairedPreInstanceId && claim.hasPairPreName && candidate.hasName
                    && candidate.name.isNotEmpty() && claim.pairPreName == candidate.name)))
            return true;
    return false;
}
inline juce::String pairedLabel (const juce::String& name)
{ return name.startsWith ("PRE ") ? name : juce::String (prefix) + name; }
}

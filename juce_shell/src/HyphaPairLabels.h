#pragma once
#include <juce_core/juce_core.h>
#include <utility>
#include <map>
#include <set>
#include <iterator>

namespace hypha::pair_labels
{
inline constexpr auto prefix = "PRE  ";
inline constexpr auto unpaired = "NO PRE";
inline constexpr auto choose = "Choose PRE";
inline constexpr auto locked = "Locked during playback";
inline constexpr auto emptyMenuNextStep (bool stoppedMeasurementMode) noexcept
{
    return stoppedMeasurementMode
        ? "For AUTO or SIGNAL, put PRE immediately before POST on the measurement track."
        : "To compare, put PRE before processing and select it in POST.";
}
inline constexpr auto occupiedNextStep = "For a PRE in use, stop playback and unpair the other POST first.";
inline constexpr auto changed = "PRE changed";
inline constexpr bool isPairMenuChange (int result, int candidates) noexcept
{
    return result == 11 || (result >= 100 && result - 100 < candidates);
}
inline constexpr auto waitingForExact = "Waiting for the selected PRE. Check that PRE is still on the intended track, or choose another PRE.";
inline constexpr auto choiceNotConfirmed (bool differentCandidate) noexcept
{
    return differentCandidate ? "The PRE in the list changed. Select the PRE on your track again. This choice did not connect a different PRE."
                              : "The selected PRE was not confirmed. Open the PRE list and select it again. This choice did not connect a different PRE.";
}

inline constexpr auto checkTrack = "Check the PRE track before connecting"; // REAPER manual-choice candidate
inline constexpr auto candidatePrefix = "+ ";
inline constexpr auto candidateShort = "+ PRE"; // a candidate whose name does not fit the badge
inline constexpr auto menuPrefix = "PRE: ";
inline constexpr auto candidateHelp = u8"Click to connect\n▼ All PREs";
inline juce::String candidateLabel (const juce::String& name, const juce::String& id)
{
    juce::ignoreUnused (id);
    const auto visibleName = name.trim();
    return juce::String (candidatePrefix) + (visibleName.isNotEmpty() ? visibleName : juce::String ("PRE"));
}
inline juce::String candidateTooltip (const juce::String& name, const juce::String& id)
{
    const auto visibleName = name.trim();
    return (visibleName.isNotEmpty() ? visibleName + " / " : juce::String ("PRE / ID ")) + id + "\n" + juce::String::fromUTF8 (candidateHelp);
}
inline juce::String shortTooltip (const juce::String& name, const juce::String& id)
{
    const auto visibleName = name.trim();
    return (visibleName.isNotEmpty() ? visibleName + " / " : juce::String ("PRE / ID ")) + id + "\n" + choose;
}
template<class Candidate>
juce::String displayName (const Candidate& candidate)
{
    const auto visibleHost = candidate.hostName.trim();
    const auto visibleName = candidate.hasName ? candidate.name.trim() : juce::String {};
    auto label = visibleHost;
    if (candidate.chainPosition >= 0)
        label += (label.isNotEmpty() ? " / " : "")
            + juce::String ("FX ") + juce::String (candidate.chainPosition + 1);
    if (visibleName.isNotEmpty() && visibleName != visibleHost)
        label += (label.isNotEmpty() ? " / " : "") + visibleName;
    return label;
}
// Group by the words used in the menu, including a track named like the fallback.
inline juce::String menuRowBase (const juce::String& name)
{
    return name.isEmpty() ? juce::String ("Unnamed candidate") : name;
}
template<class Candidate>
bool needsLocationGuide (const Candidate& candidate)
{
    return candidate.hostName.trim().isEmpty() || candidate.chainPosition < 0;
}
struct ExactLess { bool operator() (const juce::String& a, const juce::String& b) const { return a.compare (b) < 0; } };
struct FoldedLess { bool operator() (const juce::String& a, const juce::String& b) const { return a.compareIgnoreCase (b) < 0; } };

// One immutable, menu-local presentation index. It has no authority over a later click.
class MenuLabelIndex
{
    struct Group { int count = 0; std::map<juce::String, int, ExactLess> ordinal; };
    std::map<juce::String, Group, FoldedLess> groups;
    std::set<juce::String, ExactLess> identities;
    std::map<juce::String, int, ExactLess> shortLengths;
    int prefixLength (const juce::String& id) const
    {
        auto length = juce::jmin (8, id.length());
        const auto position = identities.lower_bound (id);
        auto next = position;
        if (next != identities.end() && *next == id) ++next;
        const auto previous = position == identities.begin() ? identities.end() : std::prev (position);
        // A collision with any distinct ID must occur in one of the two lexical neighbours.
        for (; length < id.length(); ++length)
        {
            const auto prefix = id.substring (0, length);
            if ((previous == identities.end() || ! previous->startsWith (prefix))
                && (next == identities.end() || ! next->startsWith (prefix))) break;
        }
        return length;
    }
    template<class Candidate> static juce::String base (const Candidate& item)
    {
        return menuRowBase (displayName (item));
    }
public:
    template<class Candidates> explicit MenuLabelIndex (const Candidates& candidates)
    {
        for (const auto& item : candidates)
        {
            auto& group = groups[base (item)];
            group.ordinal[item.instanceId] = ++group.count;
            identities.insert (item.instanceId);
        }
        // O(N log N) sorted distinct identities, with at most 64 prefix characters per ID.
        for (const auto& id : identities) shortLengths.emplace (id, prefixLength (id));
    }
    template<class Candidate> juce::String label (const Candidate& candidate, bool alwaysShowId = false,
                                                  juce::String* fullDetails = nullptr) const
    {
        auto label = base (candidate);
        int equal = 0, shownNumber = 0;
        if (const auto group = groups.find (label); group != groups.end())
        {
            equal = group->second.count;
            if (const auto it = group->second.ordinal.find (candidate.instanceId); it != group->second.ordinal.end())
                shownNumber = it->second;
        }
        const bool numbered = equal > 1 && shownNumber > 0;
        if (numbered) label += " (#" + juce::String (shownNumber) + ")";
        const auto id = candidate.instanceId;
        if (fullDetails != nullptr) *fullDetails = id.isNotEmpty() ? label + " / ID " + id : label;
        if (numbered || alwaysShowId || needsLocationGuide (candidate))
        {
            const auto found = shortLengths.find (id);
            const auto length = found != shortLengths.end() ? found->second : prefixLength (id);
            if (id.isNotEmpty()) label += " / ID " + id.substring (0, length);
        }
        return label;
    }
};
template<class Candidates, class Candidate>
juce::String menuLabel (const Candidates& candidates, const Candidate& candidate, bool alwaysShowId = false,
                         juce::String* fullDetails = nullptr)
{
    const auto renderedBase = [] (const auto& item) -> juce::String {
        return menuRowBase (displayName (item));
    };
    auto label = renderedBase (candidate);
    int equal = 0, shownNumber = 0;
    for (const auto& other : candidates)
        if (renderedBase (other).equalsIgnoreCase (label))
        {
            ++equal;
            if (other.instanceId == candidate.instanceId) shownNumber = equal;
        }
    // The ordinal is a list number, not an insert number. A competing same-name
    // instance can move it on reopen, so also retain a stable identity prefix.
    const bool numbered = equal > 1 && shownNumber > 0;
    if (numbered) label += " (#" + juce::String (shownNumber) + ")";
    const auto id = candidate.instanceId;
    if (fullDetails != nullptr)
        *fullDetails = id.isNotEmpty() ? label + " / ID " + id : label;
    // When position is incomplete, give the user a stable identifier even for one row.
    if (numbered || alwaysShowId || needsLocationGuide (candidate))
    {
        auto length = juce::jmin (8, id.length());
        for (; length < id.length(); ++length)
        {
            const auto shortId = id.substring (0, length);
            bool collision = false;
            for (const auto& other : candidates)
                if (other.instanceId != id && other.instanceId.startsWith (shortId))
                {
                    collision = true;
                    break;
                }
            if (! collision) break;
        }
        if (id.isNotEmpty()) label += " / ID " + id.substring (0, length);
    }
    return label;
}
// Recovery paints two named roles. The full list still determines duplicate
// ordinals, but unrelated PREs do not need a formatted label each editor tick.
template <class Candidates>
std::pair<juce::String, juce::String> recoveryPairLabels (const Candidates& candidates,
    const juce::String& firstId, const juce::String& secondId)
{
    std::pair<juce::String, juce::String> labels;
    for (const auto& candidate : candidates)
    {
        if (candidate.instanceId.isEmpty()) continue;
        const bool first = candidate.instanceId == firstId;
        const bool second = candidate.instanceId == secondId;
        if (! first && ! second) continue;
        const auto label = menuLabel (candidates, candidate, true); // never infer an ID field from track-name text
        if (first) labels.first = label;
        if (second) labels.second = label;
        if (labels.first.isNotEmpty() && labels.second.isNotEmpty()) break;
    }
    return labels;
}
// Read-only detail text for the row. A missing value is not an inferred track or FX position.
inline constexpr const char* locationDetail (bool seenTrack, int chainPosition) noexcept
{
    if (seenTrack && chainPosition >= 0) return nullptr;
    if (seenTrack) return "Insert not shown: check the DAW";
    if (chainPosition >= 0) return "Track not shown: check the DAW";
    return "Track and insert not shown";
}
// This is a menu hint only. Never infer location, pairing authority or insert order.
template <class Candidates>
const char* locationHint (const Candidates& candidates)
{
    bool missingTrack = false, missingInsert = false;
    for (const auto& c : candidates)
    {
        missingTrack |= c.hostName.trim().isEmpty();
        missingInsert |= c.chainPosition < 0;
    }
    if (missingTrack && missingInsert)
        return "Check the PRE track and insert where its location is not shown";
    if (missingTrack) return "Check the PRE track name in your DAW";
    if (missingInsert) return "Check the PRE insert position in your DAW";
    return nullptr;
}
// Claims are a local copy for display or the existing automatic commit reread. No cache across
// opens/commits: an exact ID outranks legacy name, and duplicate names remain conservatively owned.
class ClaimIndex
{
    std::set<juce::String, ExactLess> ids, legacyNames;
public:
    template<class Claims> ClaimIndex (const juce::String& ownInstanceId, const Claims& claims)
    {
        for (const auto& claim : claims)
            if (claim.instanceId != ownInstanceId)
            {
                if (claim.hasPairedPreInstanceId) ids.insert (claim.pairedPreInstanceId);
                else if (claim.hasPairPreName) legacyNames.insert (claim.pairPreName);
            }
    }
    template<class Candidate> bool claimed (const Candidate& candidate) const
    {
        return ids.count (candidate.instanceId) != 0
            || (candidate.hasName && candidate.name.isNotEmpty() && legacyNames.count (candidate.name) != 0);
    }
};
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
{ return name == "PRE" || name.startsWith ("PRE ") ? name : juce::String (prefix) + name; }
}

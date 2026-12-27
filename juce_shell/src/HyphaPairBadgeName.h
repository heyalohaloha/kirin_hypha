#pragma once
#include "HyphaLanguage.h"
#include "HyphaPairLabels.h"
#include <chrono>
#include <future>
#include <utility>

// The full description follows the PRE list. For an anonymous row the cache
// keeps the menu number in the tooltip and puts just PRE on the connected badge.
namespace hypha::pair_labels
{
template <class Candidates>
juce::String badgeName (const Candidates& candidates, const juce::String& pairedId, const juce::String& givenName)
{
    const auto wordsOf = [] (const auto& c) {
        const auto name = c.hasName ? c.name.trim() : juce::String {};
        return name.isNotEmpty() ? name : c.hostName.trim();
    };
    juce::String words = givenName.trim(), rowBase, track;
    int position = -1;
    bool listed = false;
    for (const auto& c : candidates)
        if (c.instanceId == pairedId)
        {
            if (words.isEmpty()) words = wordsOf (c);
            rowBase = displayName (c);
            track = c.hostName.trim();
            position = c.chainPosition;
            listed = true;
        }
    bool shared = false;
    const auto group = menuRowBase (rowBase);
    int equal = 0, number = 0; // the same grouping and order as the list's "#n"
    for (const auto& c : candidates)
    {
        const bool own = c.instanceId == pairedId;
        if (! own && words.isNotEmpty() && wordsOf (c).equalsIgnoreCase (words)) shared = true;
        if (! menuRowBase (displayName (c)).equalsIgnoreCase (group)) continue;
        ++equal;
        if (own) number = equal;
    }
    if (words.isEmpty() && ! listed) return i18n::tr ("PRE connected"); // the scan has not listed it
    if (words.isEmpty() && rowBase.isEmpty()) // nothing names it: the list's own words and number
        return equal > 1 ? i18n::tr ("Unnamed candidate (#%1)").replace ("%1", juce::String (number))
                         : juce::String ("PRE");
    const auto label = words.isNotEmpty() ? words : rowBase;
    if (! shared && words.isNotEmpty()) return label;
    if (equal > 1) return label + " (#" + juce::String (number) + ")";
    if (words.isEmpty()) return label;
    if (position >= 0) return label + " / FX " + juce::String (position + 1);
    return track.isNotEmpty() && track != words ? label + " / " + track : label;
}

// The editor asks every tick. A candidate scan reads files (more than 1 ms with many PREs), so it
// runs off the screen thread, and only for a new PRE, a new name or after three seconds (a removed PRE is called that within five). `read` runs
// on the worker and says whether it read the whole list; `arrange` (host names and the list's order) runs back on the screen thread.
template <class Candidates>
class BadgeNameCache
{
public:
    template <class Read, class Arrange>
    juce::String get (const juce::String& pairedId, const juce::String& givenName, double nowSeconds,
                      Read&& read, Arrange&& arrange)
    {
        const auto key = pairedId + "\n" + givenName + "\n" + juce::String (static_cast<int> (i18n::current()));
        if (key != shownKey)
        {
            shownKey = key;
            nextAt = nowSeconds;
            label = givenName.trim().isNotEmpty() ? givenName.trim() : i18n::tr ("PRE connected");
            detail.clear();
            missed = 0;
        }
        if (scan.valid() && scan.wait_for (std::chrono::seconds (0)) == std::future_status::ready)
        {
            auto [candidates, whole] = scan.get();
            if (scanKey == shownKey)
            {
                arrange (candidates);
                label = badgeName (candidates, pairedId, givenName);
                detail.clear();
                // One look can come before a new PRE has written itself. Two in a row: it was removed.
                bool listed = false;
                for (const auto& c : candidates)
                    if (c.instanceId == pairedId)
                    {
                        listed = true;
                        if (givenName.trim().isEmpty() && displayName (c).isEmpty() && label != "PRE")
                        {
                            detail = label;
                            label = "PRE";
                        }
                        break;
                    }
                missed = listed ? 0 : missed + (whole ? 1 : 0); // a list that was not read to its end proves nothing
                if (missed == 1) nextAt = nowSeconds + 1.0;
                if (missed > 1 && label == i18n::tr ("PRE connected")) label = i18n::tr ("PRE not found"); // a name stays
            }
        }
        if (! scan.valid() && nowSeconds >= nextAt)
        {
            scanKey = shownKey;
            nextAt = nowSeconds + 3.0;
            scan = std::async (std::launch::async, std::forward<Read> (read));
        }
        return label;
    }
    void settle() const { if (scan.valid()) scan.wait(); } // for tests: the worker's answer is ready
    const juce::String& numberedDetail() const noexcept { return detail; }
    void forget() { shownKey.clear(); scanKey.clear(); detail.clear(); } // the connection changed: read again next time
private:
    juce::String shownKey, scanKey, label, detail;
    double nextAt = 0.0;
    int missed = 0;
    std::future<std::pair<Candidates, bool>> scan; // its destructor waits for the worker, so no scan outlives the editor
};

// Empty while no PRE is connected: the badge then keeps its ordinary words.
template <class Cache, class Processor>
juce::String connectedBadge (Cache& cache, Processor& processor, double nowSeconds)
{
    const auto id = processor.pairedPreInstanceId();
    if (id.isEmpty() || processor.pairStatus() != 2) { cache.forget(); return {}; } // KIRIN_PAIR_STATUS_PAIRED
    auto given = processor.livePairHeadingName();
    if (const auto kept = processor.pairDisplayName(); given.isEmpty() && kept != "PRE " + id.substring (0, 8))
        given = kept;
    return cache.get (id, given, nowSeconds, [&processor] { bool whole = false; auto list = processor.enumeratePreCandidates (&whole); processor.applyPublishedTrackNames (list); return std::pair { list, whole }; },
                      [&processor] (auto& list) { processor.arrangePreCandidatesForMenu (list); });
}
}

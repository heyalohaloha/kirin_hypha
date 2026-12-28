#pragma once
#include "../HyphaLanguage.h"

namespace hypha::measure_face
{
// `reason` is the word after "CPU STATE UNKNOWN " in the stored status. Only what the
// screen can explain to the user is named; the rest is "unread".
inline const char* loadTimeKey (const juce::String& reason) noexcept
{
    if (reason == "COUNT") return "PRE to POST time: not enough readings";
    if (reason == "THREAD") return "PRE to POST time: not available, PRE and POST ran on separate threads";
    return "PRE to POST time: could not be read";
}
inline juce::String loadTimeReason (const juce::String& status)
{ return status.fromFirstOccurrenceOf ("CPU STATE UNKNOWN ", false, false).upToFirstOccurrenceOf (" ", false, false); }

// "PARTIAL 3  HW UNCALIBRATED  IMD+ALIAS BELOW PRE OR VARYING" is assembled from
// parts, so it matches no catalog entry as a whole. The stored words stay as they
// are; only the Japanese screen reads them part by part. Empty: not such a status.
inline juce::String partialStatusText (const juce::String& status)
{
    if (! status.startsWith ("PARTIAL ")) return {};
    if (i18n::current() != i18n::Language::japanese)
    {   // English keeps the stored words, except the internal one for the PRE to POST time.
        const auto reason = loadTimeReason (status);
        return reason.isEmpty() ? juce::String()
             : status.replace ("CPU STATE UNKNOWN " + reason, i18n::tr (loadTimeKey (reason)));
    }
    const auto count = status.substring (8).upToFirstOccurrenceOf (" ", false, false);
    if (count.isEmpty() || ! count.containsOnly ("0123456789")) return {};
    auto text = i18n::tr ("Partial, items missing {count}").replace ("{count}", count);
    if (status.contains ("CPU STATE UNKNOWN")) text << "  " << i18n::tr (loadTimeKey (loadTimeReason (status)));
    if (status.contains ("HW UNCALIBRATED")) text << "  " << i18n::tr ("Hardware not calibrated");
    const bool imd = status.contains ("IMD"), alias = status.contains ("ALIAS");
    if (imd || alias)
        text << "  " << i18n::tr (imd && alias ? "IMD and alias below PRE or varying"
                                  : imd ? "IMD below PRE or varying" : "Alias below PRE or varying");
    return text;
}
}

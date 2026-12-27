#pragma once

#include <juce_core/juce_core.h>
#include "HyphaLanguage.h"

#include <array>

// The help line (PluginEditorHelpLine.cpp, HyphaHelpLineBar.h). Pointing at a graph, a value or a
// tab, the line has the whole footer row (about 850 px at 300%) and shows the help as the bubble
// has it, in as many lines as it needs (HyphaHelpLineBar.h). Pointing at a control in the footer, the
// line has only the status at the left (326 px at 300%), so the footer controls' helps have a short
// version in `footer`. All in English; the Japanese is in the catalog
// (HyphaJapaneseHelpLine.cpp) like every screen sentence. The bubble at 200% and below keeps the
// full help.
namespace hypha::help_line
{
struct Shortened
{
    const char* help;
    const char* line;
};

// The footer's own controls: only the status at the left of the footer is theirs.
inline constexpr std::array<Shortened, 20> footer {{
    { "Stereo shape over 80 ms: vertical is shared sound, horizontal is difference. BAL and CORR use 3 s.",
      "80 ms: vertical shared, horizontal difference" },
    { "Match levels and compare while the song plays", "Match levels and compare" },
    { "Match PRE and POST using the selected portion of paired audio", "Match PRE and POST on the chosen range" },
    { "Match A to B loudness over the latest four seconds", "Match A to B over the latest 4 s" },
    { "MATCH is on. Press MATCH to turn it off; MATCH again and AUTO are in MENU", "MATCH is on. Press MATCH to turn it off" },
    { "AUTO: A follows B loudness within 0.5 dB, up to 6 dB from your MATCH, lower if the TP ceiling needs it. Press AUTO to turn MATCH off; MATCH again and AUTO are in MENU", "AUTO: A follows B. Press to turn MATCH off" },
    { "MATCH stopped at the true-peak ceiling: A is still quieter than B. Press to turn MATCH off; MATCH again is in MENU", "MATCH at TP ceiling. Press to turn it off" },
    { "Finish Record before PRE / POST Blind", "Finish Record before Blind" },
    { "Switch between PRE and POST while playing. Comparison continues when this window closes",
      "Switch PRE and POST while the song plays" },
    { "Return POST to its normal level; it rises by the amount shown", "Return POST to its normal level" },
    { "End Blind Compare and return to live A. / END returns to A", "End Blind Compare and return to live A." },
    { "Start a separate Version Blind trial. CHECK SET settings and facts are hidden.",
      "Start a separate Version Blind trial." },
    { "AUTO: PRE follows POST loudness within 0.5 dB, up to 6 dB from your MATCH, lower if the TP ceiling needs it. Press to turn MATCH off; MATCH again and AUTO are in MENU",
      "AUTO: PRE follows POST. Press to turn MATCH off" },
    { "MATCH stopped at the true-peak ceiling: PRE is still quieter than POST. Press to turn MATCH off; MATCH again is in MENU",
      "MATCH stopped at the true-peak ceiling" },
    { "MATCH is on. Press to turn it off; MATCH again and AUTO are in MENU", "MATCH is on. Press to turn it off" },
    { "MATCH is off: PRE and POST play at their own levels. Press to turn the same MATCH on", "MATCH is off. Press to turn it on" },
    { "MATCH is off: A and B play at their own levels. Press MATCH to turn the same MATCH on", "MATCH is off. Press MATCH to turn it on" },
    { "Match PRE to POST loudness over the latest four seconds", "Match PRE to POST over the latest 4 s" },
    { "Listen to PRE, the input of this chain, at the level MATCH set", "Listen to PRE at the MATCH level" },
    { "Listen to PRE, the input of this chain. MATCH levels it to POST", "Listen to PRE, the input of this chain" },
}};

// `wholeRow`: the line has the whole footer row (true) or only the status at its left (false).
inline juce::String forLine (const juce::String& help, bool wholeRow)
{
    // A bubble's later lines repeat the control's own name; the line keeps the first.
    const auto first = help.upToFirstOccurrenceOf ("\n", false, false);
    // LISTEN's accessible tooltip is already localized; preserve its compact footer wording.
    if (! wholeRow && first == i18n::tr ("Listen to PRE, the input of this chain. MATCH levels it to POST"))
        return "Listen to PRE, the input of this chain";
    if (! wholeRow && first == i18n::tr ("Listen to PRE, the input of this chain, at the level MATCH set"))
        return "Listen to PRE at the MATCH level";
    // ATTACK's band chips: the band, its range and how a hit is measured; switching stays in the bubble.
    if (wholeRow && first.startsWith ("Octave band ") && first.contains ("; switching"))
        return first.upToFirstOccurrenceOf ("; switching", false, false) + ".";
    if (! wholeRow)
        for (const auto& entry : footer)
            // Some controls set their help already translated.
            if (first == entry.help || first == i18n::tr (entry.help)) return entry.line;
    return first;
}
}

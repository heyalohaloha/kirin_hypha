#include "HyphaReferenceCheckNow.h"
#include "HyphaLanguage.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceNavigationModel.h"
#include "HyphaReferenceStatusModel.h"

namespace hypha::reference_ui
{
namespace
{
juce::String sectionName (reference_audition::CuePart part)
{
    using Part = reference_audition::CuePart;
    switch (part)
    {
        case Part::chorus: return i18n::tr ("chorus");
        case Part::whole: return i18n::tr ("the whole song");
        case Part::loudest: return i18n::tr ("loudest 30 s");
        case Part::cue: case Part::unknown: break;
    }
    return "Cue";
}

juce::String configuredSong (const State& state)
{
    if (state.candidateName.isNotEmpty()) return state.candidateName;
    const auto groups = checkGroups (state.checks);
    if (const auto* group = currentGroup (groups, state.checkId))
        for (const auto& option : group->songs)
            // The empty candidate ID marks the placeholder, not its label: a real song can use those words.
            if (option.id == state.checkId
                && option.id.fromFirstOccurrenceOf ("/", false, false).isNotEmpty()) return option.label;
    return {};
}

juce::String compareText (const State& state)
{
    if (state.listeningChecks.count (state.checkId.upToFirstOccurrenceOf ("/", false, false)) > 0
        || ! cueComparisonWindowReady (state)) return {};
    const auto englishWindow = state.song.shown ? songALegend (state.song.aSlots) : aWindowLegend (state.aKirin->frames);
    if (state.song.shown && state.song.aSlots <= 0) return {};
    const auto wholeC = state.song.shown || state.cueSubstitute == CueSubstitute::wholeSong
        || state.cuePart == reference_audition::CuePart::whole;
    const auto time = state.song.shown ? englishWindow.fromLastOccurrenceOf (" ", false, false) : englishWindow.substring (7);
    const auto a = state.song.shown ? i18n::tr ("A from the start %1").replace ("%1", time)
        : i18n::tr ("A's last %1").replace ("%1", time.replace (" s", i18n::tr (" s")));
    const auto c = wholeC ? i18n::tr ("C's whole song")
                         : i18n::tr ("C's %1").replace ("%1", sectionName (state.cuePart));
    const auto prefix = i18n::current() == i18n::Language::japanese ? juce::String (" ") : juce::String ("  /  ");
    return prefix + i18n::tr ("Compared: %1 and %2").replace ("%2", a).replace ("%1", c);
}
}

juce::StringArray checkNowLines (const State& state)
{
    if (! state.separateComparisons || state.comparisonSlot != 2 || isBlindSession (state.blindPhase)) return {};
    if (preparationFailed (state.rolePreparation)) return { i18n::tr ("C: Check the file in Kirin OS") };
    const auto song = configuredSong (state);
    // C が鳴っていない間は「次のC」と言う（今鳴っている物は中央の 1 つだけ）。選んだだけ・読み込みを待つ間は A が鳴っている。
    const bool audible = state.audibleComparisonSlot == 2 && state.transportPlaying && state.bSelected && state.audibleHeard;
    const auto lead = i18n::tr (audible ? "C plays %1" : "Next on C: %1");
    const auto withSong = i18n::tr (audible ? "C plays %1, %2" : "Next on C: %1, %2");
    juce::String full, shortLine;
    if (state.followA)
    {
        const auto whole = i18n::tr ("the whole song from A's position");
        const auto offset = std::isfinite (state.followOffsetSeconds) && std::abs (state.followOffsetSeconds) >= 0.005
            ? " " + followOffsetText (state.followOffsetSeconds) : juce::String();
        shortLine = lead.replace ("%1", whole + offset);
        if (song.isNotEmpty()) full = withSong.replace ("%2", whole + offset).replace ("%1", song);
    }
    else if (std::isfinite (state.cueStartSeconds) && std::isfinite (state.cueEndSeconds)
             && state.cueStartSeconds >= 0.0 && state.cueEndSeconds > state.cueStartSeconds
             && state.cueEndSeconds <= static_cast<double> (std::numeric_limits<int>::max()))
    {
        const auto section = sectionName (state.cuePart) + " " + referenceCueClock (state.cueStartSeconds)
                           + "-" + referenceCueClock (state.cueEndSeconds);
        const auto running = state.cueLoops ? i18n::tr ("%1, looped").replace ("%1", section) : section;
        shortLine = lead.replace ("%1", running);
        if (song.isNotEmpty()) full = withSong.replace ("%2", running).replace ("%1", song);
    }
    else if (song.isNotEmpty()) full = lead.replace ("%1", song);

    juce::StringArray choices;
    const auto compare = compareText (state);
    if (compare.isNotEmpty() && (full.isNotEmpty() || shortLine.isNotEmpty()))
        choices.add ((full.isNotEmpty() ? full : shortLine) + compare);
    if (full.isNotEmpty()) choices.add (full);
    if (shortLine.isNotEmpty()) choices.add (shortLine);
    return choices;
}
}

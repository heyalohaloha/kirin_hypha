#pragma once
#include "HyphaDisplayNumber.h"
#include "HyphaDisplayDecimal.h"

// Included only by PluginEditorLiveCompare.cpp.
juce::String signedDb (double db)
{
    if (! std::isfinite (db)) return juce::String::fromUTF8 (u8"—");
    const auto rounded = hypha::display_decimal::rounded (db, 2);
    return (rounded > 0.0 ? "+" : "") + hypha::display_number::fixed (rounded, 2) + " dB";
}
juce::String magnitudeDb (double db)
{
    return signedDb (std::fabs (db)).trimCharactersAtStart ("+");
}
juce::String matchMeasuredDetail (const MatchPlan& plan)
{
    if (! hypha::live_compare_ui::hasMeasuredMatchDetail (plan.failure == MatchFailure::none,
            plan.generationBound, plan.proofBound, plan.measuredSeconds)) return {};
    const auto basis = plan.wholeOwnerBound ? "ALL PLAYED" : "Recent paired audio";
    return " / " + hypha::i18n::tr ("%1: %2 s measured")
        .replace ("%1", hypha::i18n::tr (basis))
        .replace ("%2", hypha::display_number::fixedAscii (plan.measuredSeconds, 1));
}
// INV-LC7: the offset as a fact, without a judgement (R-22), in milliseconds at the rate the ring
// counts in. The host's rate is not read here: a processor prepared without it reports none.
juce::String offsetText (std::int64_t lag, double sampleRate, bool candidate)
{
    if (sampleRate <= 0.0)
        return {};
    const auto ms = std::fabs (static_cast<double> (lag)) * 1000.0 / sampleRate;
    return juce::String (candidate ? "A " : "PRE ") + hypha::display_number::fixedAscii (ms, 2) + (lag < 0 ? " ms early" : " ms late");
}
// INV-LC28: the amount the audition's read position already takes up.
juce::String alignedText (double ms, bool candidate)
{
    return juce::String (candidate ? "A " : "PRE ") + hypha::display_number::fixedAscii (ms, 2) + " ms aligned";
}

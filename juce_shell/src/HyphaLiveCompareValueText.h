#pragma once

// Included only by PluginEditorLiveCompare.cpp.
juce::String signedDb (double db)
{
    const auto hundredths = juce::roundToInt (db * 100.0);
    if (hundredths == 0)
        return "0.00 dB";
    const auto magnitude = std::abs (hundredths);
    return juce::String (hundredths > 0 ? "+" : "-") + juce::String (magnitude / 100) + "."
         + juce::String (magnitude % 100).paddedLeft ('0', 2) + " dB";
}
juce::String magnitudeDb (double db)
{
    return signedDb (std::fabs (db)).trimCharactersAtStart ("+");
}
juce::String matchMeasuredDetail (const MatchPlan& plan)
{
    if (plan.measuredSeconds <= 0.0) return {};
    const auto basis = plan.wholeOwnerBound ? "ALL PLAYED" : "Recent paired audio";
    return " / " + hypha::i18n::tr ("%1: %2 s measured")
        .replace ("%1", hypha::i18n::tr (basis))
        .replace ("%2", juce::String (plan.measuredSeconds, 1));
}
// INV-LC7: the offset as a fact, without a judgement (R-22), in milliseconds at the rate the ring
// counts in. The host's rate is not read here: a processor prepared without it reports none.
juce::String offsetText (std::int64_t lag, double sampleRate, bool candidate)
{
    if (sampleRate <= 0.0)
        return {};
    const auto ms = std::fabs (static_cast<double> (lag)) * 1000.0 / sampleRate;
    return juce::String (candidate ? "A " : "PRE ") + juce::String (ms, 2) + (lag < 0 ? " ms early" : " ms late");
}
// INV-LC28: the amount the audition's read position already takes up.
juce::String alignedText (double ms, bool candidate)
{
    return juce::String (candidate ? "A " : "PRE ") + juce::String (ms, 2) + " ms aligned";
}

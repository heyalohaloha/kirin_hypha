#pragma once
#include "HyphaLanguage.h"
#include "app_compare/PostHelperRefControl.h"
#include <cmath>

namespace hypha::reference_ui::app_levels
{
struct Flags { bool handedOff, deficit, peak; };
inline Flags present (const app_compare::PostAppSnapshot& state, bool live, bool ready, bool heard, bool wide,
                      juce::String& title, juce::String& detail, juce::String& level)
{
    using Volume = app_compare::PostAppSnapshot::DirectVolume;
    const auto tr = [] (const char* key) { return hypha::i18n::tr (key); };
    const bool handoff = live && state.generation && state.directVolume != Volume::none;
    const bool deficit = ! handoff && live && ready && state.generation && ! state.matchPaused && state.matchShortfallDb > 0.5f;
    const bool peak = ! handoff && heard && state.peakShortfallDb > 0.5f;
    if (deficit)
    {
        level = tr ("Initial gap: APP %1 dB lower").replace ("%1", juce::String (state.matchShortfallDb, 1));
        if (wide)
        {
            detail = tr ("APP peak ceiling: -1 dBTP");
            if (state.initialAppGainKnown)
            {
                const auto rounded = std::round (10.f * state.initialAppGainDb) / 10.f;
                const auto sign = rounded > 0.f ? "+" : "";
                detail = tr ("Initial APP gain: %1 dB (ceiling -1 dBTP)")
                    .replace ("%1", juce::String (sign) + juce::String (rounded == 0.f ? 0.f : rounded, 1));
            }
        }
    }
    if (peak)
    {
        if (deficit) (wide ? detail : title) = level + (wide ? " / " + detail : juce::String {});
        level = tr ("Loud parts %1 dB quieter").replace ("%1", juce::String (state.peakShortfallDb, 1));
    }
    if (handoff)
    {
        title = tr (heard && state.directVolume == Volume::confirmed ? "App sound is also playing directly" : "App volume changed");
        detail.clear();
        level = tr ("Reselect to rematch");
    }
    return { handoff, deficit, peak };
}
}

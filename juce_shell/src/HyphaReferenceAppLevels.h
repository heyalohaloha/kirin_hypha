#pragma once
#include "HyphaDisplayNumber.h"
#include "HyphaLanguage.h"
#include "HyphaReferenceGainText.h"
#include "app_compare/DirectAppVolumeDisplay.h"
#include "app_compare/AppMatchStatusCopy.h"
#include <cmath>

namespace hypha::reference_ui::app_levels
{
struct Flags { bool handedOff, deficit, peak; };
inline juce::String currentAmountText (const app_compare::PostAppSnapshot& state,
                                       const app_compare::AppMatchStatusCopy& copy, bool compact = false,
                                       const app_compare::AppProtectionDisplay& protection = {})
{
    const auto amount = copy.currentAmount (state, protection);
    if (amount.key == nullptr) return {};
    const auto value = amount.signedGain ? gainText (amount.db) : hypha::display_number::fixedAscii (display_decimal::rounded (amount.db, 1), 1);
    return i18n::tr (compact ? amount.compactKey : amount.key).replace ("%1", value);
}
inline juce::String currentAmountDescription (const app_compare::PostAppSnapshot& state,
                                              const app_compare::AppMatchStatusCopy& copy, bool showingReturn,
                                              const app_compare::AppProtectionDisplay& protection = {})
{
    const auto amount = showingReturn ? juce::String {} : currentAmountText (state, copy, false, protection);
    return amount.isEmpty() ? juce::String {} : " " + amount;
}
inline juce::String protectionLevelText (const app_compare::AppProtectionDisplay& display)
{
    if (! display.levelKey) return {};
    return i18n::tr (display.levelKey).replace ("%1", hypha::display_number::fixedAscii (
        display_decimal::rounded (display.db, 1), 1));
}
inline juce::String protectionDescription (const app_compare::AppProtectionDisplay& display)
{
    auto text = protectionLevelText (display);
    if (display.reasonKey) text += " " + i18n::tr (display.reasonKey);
    if (display.nextKey) text += " " + i18n::tr (display.nextKey);
    return text;
}
inline juce::String initialShortfallText (const app_compare::PostAppSnapshot& state)
{
    if (! app_compare::hasAcceptedInitialShortfall (state)) return {};
    return i18n::tr ("At match: still %1 dB quieter").replace ("%1",
        hypha::display_number::fixedAscii (display_decimal::rounded (state.matchShortfallDb, 1), 1));
}
inline juce::String initialGainAtShortfallText (const app_compare::PostAppSnapshot& state)
{
    if (! app_compare::hasAcceptedInitialShortfall (state) || !std::isfinite (state.initialAppGainDb)) return {};
    return i18n::tr ("APP gain at match: %1 dB").replace ("%1", gainText (state.initialAppGainDb));
}
inline Flags present (const app_compare::PostAppSnapshot& state,
                      const app_compare::AppProtectionDisplay& protection, bool live, bool heard,
                      juce::String& title, juce::String& detail, juce::String& level)
{
    const auto tr = [] (const char* key) { return hypha::i18n::tr (key); };
    const auto volume = app_compare::directAppVolumeDisplay (state, live, heard);
    if (app_compare::showingRematch (state))
    {
        if (volume.heading) detail += " " + tr (volume.heading);
        if (volume.level) detail += " " + tr (volume.level);
        return {};
    }
    const bool handoff = volume.level != nullptr;
    const auto initialDeficit = initialShortfallText (state);
    const bool deficit = ! handoff && initialDeficit.isNotEmpty();
    const bool peak = ! handoff && protection.levelKey != nullptr;
    if (deficit)
    {
        level = initialDeficit;
        if (!peak) detail = initialGainAtShortfallText (state);
    }
    if (peak)
    {
        if (deficit) title = level;
        level = protectionLevelText (protection);
        detail = protection.reasonKey ? tr (protection.reasonKey) : juce::String {};
        if (protection.nextKey) detail += (detail.isEmpty() ? juce::String {} : " ") + tr (protection.nextKey);
    }
    if (handoff)
    {
        if (volume.heading != nullptr) title = tr (volume.heading);
        detail.clear();
        level = tr (volume.level);
    }
    return { handoff, deficit, peak };
}
}

#pragma once
#include "../src/HyphaReferenceAppEntry.h"

namespace hypha::tests::ordinary_app_notice_contract
{
template<class Require>
void verifyEmptyAndFailedLists (Require require)
{
    using Entry = reference_ui::AppEntry;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage locale (language);
        Entry entry;
        entry.setSize (520, 320);
        Entry::Snapshot state;
        state.twoMix = true;
        state.hostLive = true;
        state.phase = Entry::Phase::unavailable;
        state.reason = Entry::Reason::noEligibleAppListed;
        entry.display (state);
        auto* app = dynamic_cast<juce::Button*> (entry.findChildWithID ("reference-app-app"));
        require (app != nullptr, "the ordinary APP action exists");
        if (app == nullptr) continue;
        const auto empty = i18n::tr ("No eligible app was listed. Open an app on this computer and press APP again.");
        require (app->getTooltip() == empty && app->getTitle() == i18n::tr ("APP: %1").replace ("%1", empty), "empty list has platform-neutral next action");
        state.reason = Entry::Reason::appListFailed;
        entry.display (state);
        const auto failed = i18n::tr ("Could not finish loading the app list. Press APP to choose again.");
        require (app->getTooltip() == failed && failed != empty, "loading failure stays distinct from an empty list");
    }
}
}

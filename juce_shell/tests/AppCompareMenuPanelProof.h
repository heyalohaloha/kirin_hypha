#pragma once
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaKirinPopupMenu.h"
#include "AppRailTypographyContract.h"
#include <algorithm>
#include <array>
#include <stdexcept>

namespace hypha::tests::app_ref
{
inline void verifyVolumeDescription (reference_ui::AppEntry& panel, const juce::Component& button)
{
    using View = app_compare::PostAppSnapshot;
    View view;
    view.generation = 7; view.selectedPid = 42;
    view.phase = View::Phase::listening;
    view.twoMix = view.hostLive = view.initialAppGainKnown = true;
    view.matchPercent = 100;
    view.directVolume = View::DirectVolume::handedOff;
    const auto check = [&] (bool repeat, bool updated) {
        panel.display (view);
        const auto text = button.getDescription();
        if (text.contains (i18n::tr ("Match levels again")) != repeat
            || text.contains (i18n::tr ("Level match updated")) != updated)
            throw std::runtime_error ("APP volume description did not follow the visible instruction");
    };
    check (true, false);
    view.directLevelWindow = {{7, 4, 4, 2, 4, 5, app_compare::matchWindowTicks}};
    check (false, true);
    for (const bool queued : { false, true })
    {
        view.rematchQueued = queued;
        view.rematchMeasuring = ! queued;
        view.rematchPercent = queued ? 0 : 37;
        view.dawSignal = view.appSignal = view.hearingApp = view.appChosen = view.appFrameReceived = true;
        view.originalWindowTicksPerSource = app_compare::matchWindowTicks;
        view.matchShortfallDb = 1.4f;
        check (false, false);
        for (auto mode : { View::DirectVolume::none, View::DirectVolume::handedOff, View::DirectVolume::confirmed })
        {
            auto active = view;
            active.directVolume = mode;
            juce::String title ("listening"), detail ("guide"), level ("progress");
            const app_compare::AppProtectionDisplay peak { "Loud parts reduced by %1 dB", nullptr,
                "Lower the app volume, then match levels again.", 4.f, true, false };
            const auto flags = reference_ui::app_levels::present (active, peak, true, true, title, detail, level);
            if (flags.handedOff || flags.deficit || flags.peak || title != "listening" || ! detail.startsWith ("guide")
                || level != "progress" || detail.contains (i18n::tr ("App sound is also playing directly"))
                    != (mode == View::DirectVolume::confirmed))
                throw std::runtime_error ("APP rematch instruction replaced by a previous level");
        }
    }
    view.rematchQueued = view.rematchMeasuring = false;
    check (false, true);
    view.directLevelWindow.reset();
    check (true, false);
    view.localDawOutputPending = true;
    check (false, false);
    view.localDawOutputPending = false;
    view.phase = View::Phase::unavailable;
    check (false, false);
}

// Display-only fixtures: do not open a desktop menu, choose an audio source,
// require permission, or touch the host. Render the actual item's look and feel.
template<class Save>
void renderCompareMenuProof(Save save)
{
    using S = app_compare::PostAppSnapshot;
    using A = app_compare::CompareMenuAction;
    constexpr auto ja = i18n::Language::japanese;
    struct Case { const char* key; S state; bool open, rematch; };
    S matched;
    matched.phase = S::Phase::listening;
    matched.generation = 71; matched.selectedPid = 8; matched.matchPercent = 100;
    matched.hostLive = matched.dawSignal = matched.hearingApp = matched.appSignal = matched.appFrameReceived = true;
    const auto name = juce::String ("TEST ONLY APP");
    name.copyToUTF8 (matched.selectedName.data(), matched.selectedName.size());
    auto noInput = matched;
    noInput.phase = S::Phase::matching; noInput.matchPercent = 0;
    noInput.appSignal = noInput.hearingApp = noInput.appFrameReceived = false;
    auto rematching = matched;
    rematching.appChosen = rematching.rematchMeasuring = true; rematching.rematchPercent = 37;
    auto ended = matched;
    ended.phase = S::Phase::idle; ended.generation = 0; ended.selectedPid = 0;
    ended.selectedName = {}; ended.matchPercent = 0; ended.hearingApp = ended.appSignal = ended.appFrameReceived = false;
    const std::array<Case, 4> cases {{{"matched", matched, true, true}, {"no-input", noInput, true, false},
                                    {"rematching", rematching, true, false}, {"ended", ended, false, false}}};
    for (auto lang : {ja, i18n::Language::english})
    {
        const i18n::ScopedLanguage language (lang);
        for (auto width : {300, 520, 900})
        {
            reference_ui::AppEntry rail;
            rail.setSize (width, 180);
            auto* anchor = rail.findChildWithID ("reference-app-options");
            if (! anchor) throw std::runtime_error ("Compare menu visual proof needs the real anchor");
            if (width == 300)
            {
                rail.setSize (300, 200);
                if (! reference_ui::AppButtonTypographyAudit::verifyNameBoundary (rail, matched))
                    throw std::runtime_error ("The APP rail, spoken description and menu must use the same single-line name");
                rail.setSize (300, 180);
            }
            const auto base = juce::String ("n1577-") + (lang == ja ? "ja-" : "en-") + juce::String (width) + "-";
            for (const auto& c : cases)
            {
                rail.display (c.state);
                if (anchor->isEnabled() != c.open || anchor->getTitle() != i18n::tr ("Compare menu")
                    || app_compare::offersInPlaceMatch (c.state) != c.rematch)
                    throw std::runtime_error ("Compare menu visual proof states");
                if (! rail.getLocalBounds().contains (anchor->getBounds()) || anchor->getBounds().isEmpty())
                    throw std::runtime_error ("Compare menu anchor clipped");
                const auto key = base + c.key;
                save (key + "-rail", rail.createComponentSnapshot (rail.getLocalBounds(), true));
                const auto gen = c.state.generation;
                const auto pid = c.state.selectedPid;
                const auto choose = app_compare::compareMenuAction (c.state, 4, gen, pid);
                if (choose != (c.rematch ? A::matchCurrent : A::none)
                    || app_compare::compareMenuAction (c.state, 4, gen + 1, pid) != A::none
                    || app_compare::compareMenuAction (c.state, 3, gen, pid) != A::none)
                    throw std::runtime_error ("Compare menu action mismatches its rendered offer");
                if (! c.open) continue; // no fabricated offscreen popup on END
                auto menu = reference_ui::compareMenuItems (name, c.rematch, true);
                auto& painter = kirin_popup::appearance();
                const auto opts = juce::PopupMenu::Options().withTargetComponent (anchor);
                // The product opens this menu with no parent and no minimum width, so it is a desktop
                // window as wide as its widest row, also beside a narrower editor. 420 px bounds it.
                int menuWidth = 0, height = 0;
                for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    const auto& row = it.getItem();
                    int ideal = 0, line = 0;
                    painter.getIdealPopupMenuItemSize (row.text, row.isSeparator, ui_contract::pairMenuItemHeight, ideal, line);
                    const auto needed = ideal + 2 * painter.getPopupMenuBorderSize();
                    if (needed > 420 || line <= 0)
                        throw std::runtime_error ((juce::String ("Compare menu text is too wide for one menu: \"")
                            + row.text + "\" needs " + juce::String (needed) + " px (line "
                            + juce::String (line) + ")").toStdString());
                    menuWidth = std::max (menuWidth, needed);
                    height += line;
                }
                const int border = painter.getPopupMenuBorderSize();
                juce::Image popup (juce::Image::ARGB, menuWidth, height + 2 * border, true);
                juce::Graphics g (popup);
                painter.drawPopupMenuBackground (g, popup.getWidth(), popup.getHeight());
                int y = border, actions = 0;
                bool fixedHeader = false;
                constexpr std::array<int, 3> ordered {4, 1, 2};
                constexpr const char* labels[] {"Match levels", "Choose another app", "End comparison (return to DAW)"};
                for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    const auto& row = it.getItem();
                    int ideal = 0, line = 0;
                    painter.getIdealPopupMenuItemSize (row.text, row.isSeparator, ui_contract::pairMenuItemHeight, ideal, line);
                    if (row.itemID == 3) fixedHeader = row.isTicked && ! row.isEnabled && row.text == name;
                    if (! row.isSeparator && ! row.isSectionHeader && row.itemID != 3)
                    {
                        if (actions >= 3 || row.itemID != ordered[static_cast<size_t> (actions)]
                            || row.text != i18n::tr (labels[actions])
                            || row.isEnabled != (row.itemID != 4 || c.rematch))
                            throw std::runtime_error ("Compare menu rows differ from the actions");
                        ++actions;
                    }
                    painter.drawPopupMenuItemWithOptions (g, {border, y, menuWidth - 2 * border, line}, false, row, opts);
                    y += line;
                }
                if (! fixedHeader || actions != 3) throw std::runtime_error ("Compare menu header counts as an action");
                save (key + "-popup", popup);
            }
        }
    }
}
}

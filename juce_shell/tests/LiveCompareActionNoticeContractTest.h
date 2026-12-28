#pragma once
#include <memory>

#include "../src/HyphaLiveCompareActionResult.h"
#include "../src/HyphaLiveCompareRecoveryText.h"
#include "../src/HyphaHelpLineText.h"
#include "../src/HyphaQueuedStartText.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "FooterNoticeContractChecks.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
// A control that cannot be used says why (2026-11-11): a greyed LISTEN and A/B keep their reason, a click
// on a disabled control hands that reason to the editor, and a greyed menu item gets a reason line.
inline void verifyGreyedEntriesSayWhy()
{
    const auto fail = [] (const char* what) { std::cerr << "Greyed entries: " << what << '\n'; std::abort(); };
    const std::unique_ptr<observatory::View> postHeap (new observatory::View(observatory::Role::post));
    auto& post = *postHeap; post.setVisible (true);
    post.setSize (900, 600);
    observatory::LiveCompareFooter state;
    state.entrySupported = true; state.entryRefusal = "Finish Record first";
    post.setLiveCompareFooter (state);
    for (const char* id : { "observatory-live-compare", "observatory-candidate-compare" })
        if (auto* entry = post.findChildWithID (id); entry == nullptr || ! entry->isVisible() || entry->isEnabled()
            || unavailable::reasonAt (entry) != "Finish Record first") fail ("greyed entry keeps its reason");
    state.entryEnabled = true; state.entryRefusal = "";
    post.setLiveCompareFooter (state);
    if (auto* entry = post.findChildWithID ("observatory-live-compare"); ! entry->isEnabled() || unavailable::reasonAt (entry).isNotEmpty())
        fail ("an open entry has no reason");
    post.setLiveCompareFooter ({});
    if (post.findChildWithID ("observatory-live-compare")->isVisible()) fail ("an unsupported POST offers no footer entry");
    juce::Component parent; juce::TextButton child; parent.addAndMakeVisible (child);
    unavailable::set (child, false, "Play A for 3 s to make a target");
    juce::String shown;
    unavailable::ClickReasons clicks ([&shown] (const juce::String& reason) { shown = reason; });
    parent.addMouseListener (&clicks, true);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent press (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                  &child, &child, now, {}, now, 1, false);
    clicks.mouseDown (press);
    if (shown != "Play A for 3 s to make a target") fail ("a click on a disabled control shows its reason");
    unavailable::set (child, true, "Play A for 3 s to make a target"); shown.clear(); clicks.mouseDown (press);
    if (shown.isNotEmpty()) fail ("a usable control says nothing");
    parent.removeMouseListener (&clicks);
    juce::PopupMenu menu; unavailable::addItem (menu, 7, "BLIND", false, "Finish Record first");
    int items = 0; bool reasonLine = false;
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
    { ++items; reasonLine = reasonLine || (it.getItem().text == "Finish Record first" && ! it.getItem().isEnabled); }
    if (items != 2 || ! reasonLine) fail ("a greyed menu item has its reason line");
}

// No DAW reports a realtime bounce, which records what a comparison plays (2026-11-11): the help of LISTEN, BLIND
// and A/B says so on its second line. The help line keeps the button's own first line; both lines have Japanese.
inline void verifyComparisonHelpSaysBounce()
{
    const auto fail = [] (const char* what) { std::cerr << "Realtime bounce help: " << what << '\n'; std::abort(); };
    const std::unique_ptr<observatory::View> postHeap (new observatory::View(observatory::Role::post));
    auto& post = *postHeap; post.setVisible (true);
    observatory::LiveCompareFooter state; state.entryEnabled = true;
    post.setLiveCompareFooter (state);
    post.setLocalBlindEntryEnabled (true);
    post.setSize (900, 600);
    for (const char* id : { "observatory-live-compare", "observatory-candidate-compare", "observatory-local-blind" })
    {
        auto* client = dynamic_cast<juce::TooltipClient*> (post.findChildWithID (id));
        const auto help = client != nullptr ? client->getTooltip() : juce::String();
        const auto first = help.upToFirstOccurrenceOf ("\n", false, false);
        const auto japanese = i18n::translate (help, i18n::Language::japanese);
        if (! help.endsWith (juce::String ("\n") + live_compare_ui::realtimeBounceNotice)) fail ("the help says what a bounce records");
        if (help_line::forLine (help, false).contains ("bounce")) fail ("the help line keeps the first line");
        const auto japaneseNotice = japanese.fromLastOccurrenceOf ("\n", false, false);
        if (japaneseNotice != juce::String::fromUTF8 (u8"リアルタイム書き出しは、比較を終了し音量の復帰後に")
            || ! japaneseNotice.contains (juce::String::fromUTF8 (u8"リアルタイム")) || japanese.contains ("Realtime")
            || japanese.contains (first)) fail ("both lines of the help have Japanese");
    }
}

// The line that says which side sounds never lies under a notice: the notice's row takes its height from the figure.
inline void verifyNoticeLeavesTheNowLine()
{
    const auto fail = [] (const char* what, juce::Rectangle<int> now, juce::Rectangle<int> strip)
    { std::cerr << "Now hearing and a notice: " << what << " now=" << now.toString() << " strip=" << strip.toString() << '\n'; std::abort(); };
    const std::unique_ptr<observatory::View> postHeap (new observatory::View (observatory::Role::post));
    auto& post = *postHeap; post.setVisible (true);
    observatory::LiveCompareFooter rail;
    rail.active = rail.matched = true;
    rail.heard = observatory::HeardSide::pre;
    int shownBoth = 0;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (auto preset : observatory::sizePresets)
        {
            post.setSize (preset.width, preset.height);
            post.setLiveCompareFooter (rail);
            for (const auto* notice : { "", live_compare_ui::autoReadinessNotice (live_compare_ui::AutoReadiness::timing) })
            {
                post.setFeedback (notice);
                const auto now = post.liveNowBounds(), strip = post.statusStripBounds();
                if (now.isEmpty()) continue;
                if (! post.getLocalBounds().contains (now)) fail ("outside", now, strip);
                if (notice[0] == 0) continue;
                ++shownBoth;
                if (now.intersects (strip) || now.intersects (post.footerNoticeBeside (0))) fail ("covered", now, strip);
                if (! post.statusStripFolded() && now.getY() < post.bodyBounds().getBottom() && now.getBottom() > post.bodyBounds().getBottom())
                    fail ("over the edge of the figure", now, post.bodyBounds());
            }
        }
        post.setFeedback ({});
    }
    if (shownBoth == 0) fail ("never shown together", {}, {});
}

inline void verifyLiveCompareActionNotices()
{
    static_assert (live_compare_ui::sameListenMenu (3, 3, 4, 4));
    static_assert (! live_compare_ui::sameListenMenu (3, 4, 4, 4));
    static_assert (! live_compare_ui::sameListenMenu (3, 3, 4, 5));
    verifyGreyedEntriesSayWhy();
    verifyComparisonHelpSaysBounce();
    verifyNoticeLeavesTheNowLine();
    const std::unique_ptr<observatory::View> postHeap (new observatory::View(observatory::Role::post));
    auto& post = *postHeap; post.setVisible (true);
    observatory::LiveCompareFooter rail;
    rail.active = rail.matched = true;
    rail.preGainTenthsDb = -125;
    rail.postHeldTenthsDb = -100;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (auto preset : observatory::sizePresets)
            for (auto readiness : { live_compare_ui::AutoReadiness::timing,
                                    live_compare_ui::AutoReadiness::match, live_compare_ui::AutoReadiness::limited })
            {
                post.setSize (preset.width, preset.height);
                post.setLiveCompareFooter (rail);
                const auto* notice = live_compare_ui::autoReadinessNotice (readiness);
                post.setFeedback (notice);
                const auto shown = text_style::shownText (notice);
                if (shown.isEmpty() || ! footer_notice::retainedInFooter (post, notice)
                    || (language == i18n::Language::japanese && shown == notice))
                {
                    std::cerr << "AUTO refusal screen lint: " << preset.width << " " << shown
                              << " footer=" << post.statusStripBounds().toString() << '\n';
                    std::abort();
                }
            }
    }
}
}

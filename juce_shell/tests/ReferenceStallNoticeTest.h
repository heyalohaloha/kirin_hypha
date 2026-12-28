#pragma once
#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceGuideIntent.h"
#include "../src/HyphaReferenceStallNotice.h"
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaReferenceStatusModel.h"
#include "../src/HyphaReferenceCheckNow.h"
#include "AppMatchAskTable.h"

// 準備が進まない・押せないときに、分かっている理由と次の一手が画面にあること（2026-12、実機の REFERENCE・APP の通しで止まった所）。
namespace hypha::tests
{
inline void verifyReferenceStallAndNextStep()
{
    using namespace reference_guide_contract;
    using Step = reference_ui::SourceStep;
    using Snapshot = app_compare::PostAppSnapshot;

    // Explicit C is permitted; default C page without that user intent is not.
    reference_ui::ReferenceGuideIntent intent;
    unsigned tested = 0;
    const auto walk = [&](auto&& self, reference_ui::ReferenceGuideIntent current,
                          bool expected, std::uint64_t editor, std::uint64_t restore, int depth) -> void
    {
        require(current.checkRequested() == expected, "H807 explicit C intent state");
        auto state = named ("ready"); state.comparisonSlot=2; state.separateComparisons=true;
        state.bSelected=false; state.audibleComparisonSlot=0; state.checkGuideRequested=expected;
        state.preparationOverdue="CHECKING"; state.checkStep=Step::preparing; state.pendingAudition={};
        auto notice=reference_ui::stallNotice(state,2);
        require(expected == notice.shown(), "H807 C stall notice only after explicit intent");
        if (!expected)
        {
            const auto guide=reference_ui::guide(state);
            const auto status=reference_ui::referenceStatusLine(state);
            require(guide.suppressPreparationRows && !guide.heading.contains("Preparing C")
                    && !guide.heading.contains("C is still not ready")
                    && !status.text.contains("No news about this song from Kirin OS"),
                    "H807 no unsolicited C guide or footer after transitions");
        }
        ++tested;
        if(depth==4)return;
        for(int event=0;event<9;++event)
        {
            auto next=current; auto e=editor,r=restore; bool wanted=false;
            if(event==0){next.choose(2,e,r);wanted=true;}
            else if(event==1)next.choose(0,e,r);
            else if(event==2)next.choose(1,e,r);
            else if(event==3)next.choose(3,e,r);
            else if(event>=4 && event<=6)next.clear(); // APP start/end/rematch
            else if(event==7){++e;next.observe(e,r);}
            else {++r;next.observe(e,r);}
            self(self,next,wanted,e,r,depth+1);
        }
    };
    intent.observe(1,1);walk(walk,intent,false,1,1,0);
    require(tested==7381,u8"H807 all state-order prefixes length 0–4");
    auto c = named ("ready");
    c.checkGuideRequested = true;
    c.separateComparisons = c.libraryReceived = c.osOnline = c.aAvailable = true;
    c.comparisonSlot = 2; c.bSelected = false; c.audibleComparisonSlot = 0;
    c.versionStep = c.checkStep = Step::preparing;
    c.versionReady = c.checkReady = false;
    c.visualTimeline.reset();
    c.rolePreparation.state = "unavailable";
    c.rolePreparation.reason = "source_unavailable";
    auto shown = reference_ui::guide (c);
    require (shown.heading == "Cannot find the C file" && shown.detail.contains ("REFERENCE"),
             "a file Kirin OS cannot find is named with the next step, not 'Preparing C'");

    require (shown.missingSlot == 2, "C's row does not say Preparing");
    require (reference_ui::checkNowLines (c).joinIntoString (" ") == i18n::tr ("C: Check the file in Kirin OS"),
             "the line above does not claim what C plays");

    c.rolePreparation = {};
    c.rolePreparation.state = "pending"; c.rolePreparation.step = "queued";
    c.preparationOverdue = "CHECKING";
    require (reference_ui::guide (c).heading == "C is waiting for its turn"
                 && reference_ui::referenceStatusLine (c).text == "C: WAITING FOR A TURN IN KIRIN OS",
             "a long queue wait says it waits for a turn, in the page and the status line");
    c.rolePreparation = {};
    shown = reference_ui::guide (c);
    require (shown.heading == "No song information for C" && shown.detail.contains ("REFERENCE"),
             "an overdue wait says why in the heading and names the next step once");
    c.osOnline = false;
    require (reference_ui::guide (c).heading == "Cannot confirm Kirin OS", "an unconfirmed Kirin OS is not the same as a missing song");
    c.osOnline = true;
    auto b = named ("ready");
    b.separateComparisons = b.libraryReceived = b.osOnline = true;
    b.comparisonSlot = 3; b.bSelected = false; b.audibleComparisonSlot = 0;
    b.songs = { { "song-a", "Synthetic reference song" } };
    b.songId = "song-a"; b.songFacts.resize (1);
    b.referenceStep = Step::preparing; b.referenceReady = false;
    b.rolePreparation.state = "unavailable";
    b.rolePreparation.reason = "source_unavailable";
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto size : { juce::Point<int> (600, 400), juce::Point<int> (900, 600) })
        {
            const std::unique_ptr<observatory::View> shellHeap (new observatory::View (observatory::Role::post));
            auto& shell = *shellHeap;
            shell.setSize (size.x, size.y);
            shell.setDomain (observatory::Domain::reference);
            shell.setExternalAnalysisBodyActive (true);
            const auto body = shell.analysisBodyBounds();
            reference_ui::Component component;
            component.setPresentationContext (presentation::forEditor (size.x, size.y));
            component.setSize (body.getWidth(), body.getHeight());
            component.setState (b);
            component.setStatusInFooter (! component.footerWouldCutStatus (shell.statusStripBounds()));
            require (! component.statusInFooter(), "B's reason moves out of the narrow footer at " + juce::String (size.x));
            juce::Image image (juce::Image::ARGB, body.getWidth(), body.getHeight(), true);
            juce::Graphics graphics (image);
            text_style::ShownTextLog text;
            component.paintEntireComponent (graphics, true);
            const auto all = text.texts();
            require (all.contains (text_style::shownText ("Cannot find the B file"))
                         || all.joinIntoString (" ").contains (i18n::tr ("Open REFERENCE in Kirin OS and check the file.")),
                     "B's chart says why it has no lines at " + juce::String (size.x) + ": " + all.joinIntoString (" | "));
            require (! all.contains (i18n::tr ("REFERENCE VALUES ARRIVE FROM KIRIN OS")),
                     "B does not promise values that cannot arrive");
        }
    }

    reference_ui::AppEntry rail;
    Snapshot app;
    app.twoMix = app.hostLive = true;
    app.phase = Snapshot::Phase::idle;
    int chosen = 0, changed = 0;
    rail.request = [&] (app_compare::PostAppAction action)
    { chosen += int (action == app_compare::PostAppAction::choose); changed += int (action == app_compare::PostAppAction::change); };
    rail.layoutIn ({ 0, 0, 588, 300 }, app, false, false, false);
    auto* choose = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-choose"));
    require (choose != nullptr && choose->isVisible() && choose->getHeight() >= 36, "the first choice is a button on the page");
    choose->onClick();
    require (chosen == 1 && changed == 0, "before a choice it opens the chooser");
    app.phase = Snapshot::Phase::choosing; app.generation = 2;
    rail.display (app);
    require (choose->isVisible(), "the button stays while an app is being chosen");
    choose->onClick();
    require (changed == 1, "while choosing it is the menu's Choose another app");
    auto* options = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-options"));
    app.phase = Snapshot::Phase::idle;
    rail.display (app);
    require (options != nullptr && ! options->isEnabled() && unavailable::reasonAt (options).isNotEmpty(),
             "the greyed compare menu says why");
    app.phase = Snapshot::Phase::listening; app.selectedPid = 99; app.matchPercent = 100;
    rail.display (app);
    require (! choose->isVisible(), "a chosen app removes the button");
    verifyAppMatchAskTable (rail);
    app.phase = Snapshot::Phase::listening;

    // 比較が時間切れで終わった知らせは面の全体に出る。「閉じる」で始める前の面へ戻り、次の終わりはまた知らせる。
    Snapshot ended;
    ended.twoMix = ended.hostLive = true;
    ended.phase = Snapshot::Phase::unavailable;
    ended.reason = app_compare::PostHelperLifecycle::Reason::deadline;
    const auto placed = [&] (const Snapshot& view) { return rail.layoutIn ({ 0, 0, 588, 300 }, rail.presented (view), true, false, false); };
    const int before = chosen + changed;
    require (placed (ended).isEmpty() && options->isEnabled() && options->getButtonText() == i18n::tr ("Close"),
             "an ended comparison offers Close on the whole-page notice");
    auto pending = ended;
    pending.awaitingAOutput = true;
    placed (pending);
    require (! options->isEnabled(), "Close waits until the DAW's normal output is back");
    placed (ended);
    options->onClick();
    require (! placed (ended).isEmpty() && options->getButtonText() == i18n::tr ("Compare menu") && ! options->isEnabled(),
             "Close returns to the ordinary REFERENCE page");
    require (chosen + changed == before, "Close sends no request to the comparison");
    require (! placed (Snapshot {}).isEmpty() && ! placed (ended).isEmpty(), "looking at another page keeps it closed");
    auto opening = ended;
    opening.phase = Snapshot::Phase::opening; opening.generation = 7;
    placed (opening);
    require (placed (ended).isEmpty(), "the next ended comparison is announced again");
}
}

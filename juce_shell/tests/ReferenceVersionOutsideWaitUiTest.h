#pragma once
#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceStatusModel.h"
#include "../src/HyphaReferencePreparationWatch.h"
#include "../src/HyphaVersionBlindScreen.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaUnavailableReason.h"
#include "../src/HyphaReferenceRuntimeView.h"

namespace hypha::tests
{
inline void verifyVersionOutsideWaitUi()
{
    using namespace reference_guide_contract;
    using Stage = reference_audition::PendingAuditionView::Stage;
    using Step = reference_ui::SourceStep;
    auto state = named ("ready");
    state.pendingAudition = {1, Stage::checking, "reference_resume_outside_version"};
    state.transportPlaying = true;
    reference_ui::PreparationWatch watch;
    watch.observe (1, Step::aligning, false, true, true, 1.0, true);
    const auto overdue = watch.observe (1, Step::aligning, false, true, true, 12.0, true);
    require (overdue.isNotEmpty(), "ordinary preparation exceeds the deadline");
    for (int sec = 12; sec <= 23; ++sec)
        require (watch.observe (1, Step::aligning, false, true, true, sec, true,
                    state.pendingAudition.waitingOutsideVersion()).isEmpty(), "outside V resets the preparation timers");
    state.preparationOverdue = overdue; // A stale editor observation cannot cover the specific guidance either.
    const auto line = reference_ui::referenceStatusLine (state);
    require (line.kind == reference_ui::StatusKind::waiting && line.text.contains ("PLAYHEAD OUTSIDE VERSION")
        && !line.text.contains (overdue), "outside V remains the final status after 11 seconds");
    state.separateComparisons = true;
    state.comparisonSlot = 1;
    state.bSelected = false;
    state.versionMediaWaiting = true;
    require (reference_ui::referenceStatusLine (state).text == "A stays live until ready. Press A to cancel.",
             "media wait takes precedence over an old position reservation");
    state.blindPhase = reference_ui::BlindPhase::active;
    state.blindStimulusOneHeard = state.blindStimulusTwoHeard = true;
    state.blindOutsideSong = false; // isolate media waiting from the independent outside-song rule
    const auto blind = reference_ui::versionBlindScreen (state);
    require (blind.instruction == "Checking the two sources. If this does not finish, press END and check the files in Kirin OS." && !blind.revealEnabled
        && blind.sourceOne == "SOURCE 1" && blind.sourceTwo == "SOURCE 2", "media wait is anonymous and cannot reveal");
    require (i18n::translate (blind.instruction, i18n::Language::japanese) == juce::String::fromUTF8 (u8"2つの音源を確認しています。終わらない時はENDを押し、Kirin OSでファイルを確認します。"),
             "Japanese says what is being checked and what to press next");
    blind_ui::ScreenComponent blindView ("ref-wait");
    blindView.setScreen (blind);
    auto* reveal = blindView.findChildWithID ("ref-wait-reveal");
    require (reveal && unavailable::reasonAt (reveal) == "Checking the two sources. If this does not finish, press END and check the files in Kirin OS.",
             "a click on disabled REVEAL receives the specific media reason instead of asking to hear both");
    const auto choose = reference_ui::runtime_view::rejectedStatus ("reference_reattach_choose_source");
    require (choose == "A stays live. Choose the source again."
        && i18n::translate (choose, i18n::Language::japanese) != choose,
        "manual selection is distinct from waiting and reuses both existing languages");
    state.versionMediaWaiting = false;
    state.blindPhase = reference_ui::BlindPhase::available;
    state.versionRejectionCode = "reference_reattach_choose_source";
    const auto recovery = reference_ui::referenceStatusLine (state);
    require (recovery.kind == reference_ui::StatusKind::unable
                 && recovery.text == reference_ui::stageLine (Step::reattachChooseSource, 1),
             "manual recovery takes precedence over an older position/prepare notice");
    state.blindPhase = reference_ui::BlindPhase::invalidated;
    require (reference_ui::versionBlindScreen (state).instruction == "Blind stopped; A plays", "expiry is a distinct state");
}
}

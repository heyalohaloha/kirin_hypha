#pragma once
#include <memory>
#include "ReferenceControlLookup.h"
#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceRuntimeStatus.h"
#include "../src/HyphaReferenceStages.h"
#include "../src/HyphaReferencePendingUI.h"
#include "../src/HyphaReferenceNotices.h"

namespace hypha::tests
{
inline void verifyMissingCheckNavigation()
{
    using reference_guide_contract::require;
    for (const auto& size : observatory::sizePresets)
    {
        if (size.width < 900) continue;
        const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
        auto& shell = *shellHeap;
        shell.setSize (size.width, size.height); shell.setDomain (observatory::Domain::reference);
        shell.setExternalAnalysisBodyActive (true);
        reference_ui::Component panel;
        panel.setVisible (true);
        panel.setPresentationContext (presentation::forEditor (size.width, size.height));
        panel.setSize (shell.analysisBodyBounds().getWidth(), shell.analysisBodyBounds().getHeight());
        auto state = reference_guide_contract::named ("ready");
        state.separateComparisons = state.blindLargeScreen = true;
        state.presets = { {"set", "CHECK SET"}, {"other", "OTHER SET"} }; state.presetId = "set";
        state.checks = { {"low/song", "Low end"}, {"dynamics/song", "Dynamics"} };
        state.checkId = "low/song";
        for (int page : {1, 3})
            for (auto step : {reference_ui::SourceStep::ready, reference_ui::SourceStep::preparing,
                              reference_ui::SourceStep::sourceUnavailable})
            {
                state.comparisonSlot = page; state.checkStep = step;
                state.checkReady = step == reference_ui::SourceStep::ready;
                state.checkArmable = true; state.transportPlaying = true;
                state.aAvailable = state.auditionBuffered = true;
                panel.setState (state);
                panel.onSelectVisualSlot = [&] (int slot) { state.comparisonSlot = slot; panel.setState (state); };
                panel.onSelectC = [] {}; // The output owner may refuse. Display still has to open.
                auto* c = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-c"));
                require (c && c->isEnabled() && panel.getComponentAt (c->getBounds().getCentre()) == c,
                         "C remains a reachable page entry even when its source is missing");
                c->onClick();
                require (state.comparisonSlot == 2, "C opens its page before a refused or queued audition");
                auto* preset = panel.findChildWithID ("reference-preset");
                require (preset && preset->isVisible() && !preset->getBounds().isEmpty(),
                         "the CHECK SET selector stays reachable after returning from B or V");
            }
    }
}

inline void verifyMissingCheckText()
{
    using reference_guide_contract::require;
    auto state = reference_guide_contract::named ("ready");
    state.checkReady = false; state.checkStep = reference_ui::SourceStep::sourceUnavailable;
    const auto openInstruction = juce::String (reference_ui::stageOf (reference_ui::SourceStep::openKirinOs).brief);
    require (!reference_ui::unavailableText (state, false).containsIgnoreCase (openInstruction),
             "a missing source must not claim Kirin OS needs opening");
    reference_audition::Snapshot runtime;
    runtime.state = reference_audition::RuntimeState::waiting;
    runtime.rejectionCode = "reference_source_unavailable";
    require (!reference_ui::runtimeStatus (runtime, state).status.containsIgnoreCase (openInstruction),
             "the missing-source status must name its own repair rather than app launch");
    using Stage = reference_audition::PendingAuditionView::Stage;
    state.pendingAudition.slot = 2;
    for (const auto stage : { Stage::sourceChanged, Stage::startFailed })
    {
        state.pendingAudition.stage = stage;
        for (const auto* code : { "reference_source_unavailable", "source_open_failed", "reference_source_open_failed" })
        {
            state.pendingAudition.reasonCode = code;
            require (reference_ui::pendingAuditionText (state) == "C STOPPED / CHECK THE AUDIO FILE LOCATION IN KIRIN OS",
                     "C identifies the missing location rather than only offering another press");
        }
    }
    state.pendingAudition.slot = 3;
    require (reference_ui::checkStoppedFileLine (state) == nullptr, "B numeric/audio controls never inherit a C reason");
    state.pendingAudition.stage = Stage::startFailed;
    require (reference_ui::pendingAuditionText (state) == "B STOPPED / CHECK FILE LOCATION IN KIRIN OS",
             "the terminal B missing file names its own role and recovery");
    state.pendingAudition.reasonCode = reference_audition::sourceReadBlocked;
    for (const auto& [slot, line] : { std::pair { 1, "V STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS" },
                                      std::pair { 2, "C STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS" },
                                      std::pair { 3, "B STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS" } })
    {
        state.pendingAudition.slot = slot;
        require (reference_ui::pendingAuditionText (state) == line
                     && i18n::translate (line, i18n::Language::japanese) != juce::String (line),
                 "a file macOS does not let the DAW read names the place that allows it");
    }
    // Allowed again before the answer: the way on is the button, not System Settings. The press itself says the same.
    state.pendingAudition.reasonCode = reference_audition::sourceReadInterrupted;
    for (const int slot : { 1, 2, 3 })
    {
        state.pendingAudition.slot = slot;
        const juce::String letter (reference_ui::roleLetter (slot));
        const auto line = reference_ui::pendingAuditionText (state);
        const auto notice = reference_ui::notice::answeredPress (state.pendingAudition, slot, "otherwise");
        require (line.startsWith (letter + " STOPPED / ") && line.endsWith ("PRESS " + letter + " AGAIN")
                     && notice.startsWith (letter + ": macOS blocked") && notice.endsWith ("Press " + letter + " again."),
                 "a file blocked for a moment asks for the same button again");
        for (const auto& text : { line, notice })
            require (i18n::translate (text, i18n::Language::japanese).contains (letter)
                         && i18n::translate (text, i18n::Language::japanese) != text, "and says so in Japanese");
        require (reference_ui::notice::answeredPress (state.pendingAudition, slot % 3 + 1, "otherwise") == "otherwise",
                 "another role's press keeps its own reason");
    }
    state.pendingAudition.slot = 3; state.pendingAudition.reasonCode = "source_open_failed";
    state.pendingAudition.reasonCode = "source_decode_failed";
    require (reference_ui::pendingAuditionText (state) == "B STOPPED / FORMAT UNREADABLE / CHECK FILE",
             "B format failure must not use the missing-file action");
    state.pendingAudition.reasonCode = "reference_source_revalidating";
    state.pendingAudition.stage = Stage::checking;
    require (reference_ui::pendingAuditionText (state).contains ("VERIFYING SOURCE"),
             "a running B revalidation is not a stopped file error");
    state.pendingAudition.slot = 2;
    state.pendingAudition.stage = Stage::checking;
    require (reference_ui::checkStoppedFileLine (state) == nullptr, "a pending read is not a failed C file");
    state.pendingAudition.reasonCode = "reference_follow_past_end";
    require (reference_ui::pendingAuditionText (state).contains ("move it back"),
             "C FOLLOW A keeps its existing outside-song instruction");

}
}

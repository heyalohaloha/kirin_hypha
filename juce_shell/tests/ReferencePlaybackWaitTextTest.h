#pragma once
#include <tuple>
#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferencePendingUI.h"
#include "../src/HyphaReferenceStatusModel.h"

namespace hypha::tests::reference_playback_wait_text_test
{
inline void verify (reference_ui::State state)
{
    using namespace reference_ui;
    using reference_guide_contract::require;
    using Stage = reference_audition::PendingAuditionView::Stage;
    state.separateComparisons = true;
    state.comparisonSlot = 3;
    state.referenceStep = SourceStep::playDaw;
    for (const auto& [live, position, playing, signal, expected, ja] : {
             std::tuple { true, true, false, 0, "DAW STOPPED / PLAY DAW", u8"DAWは停止中" },
             std::tuple { false, true, true, 2, "POST BYPASSED / ENABLE POST", u8"POSTはバイパス中" },
             std::tuple { false, true, false, 0, "WAITING FOR POST / CHECK PLAYBACK", u8"POSTの処理を待機中" } })
    {
        state.playbackWait = playbackWaitFor (live, position, playing, signal);
        state.pendingAudition = {};
        const auto line = referenceStatusLine (state);
        require (line.kind == StatusKind::waiting && line.text == expected,
                 "only factual current transport or POST state determines the wait message");
        state.pendingAudition.slot = 3;
        state.pendingAudition.stage = Stage::play;
        const auto pending = referenceStatusLine (state);
        require (pending.kind == StatusKind::waiting && pending.text.contains (expected),
                 "a queued reference uses the same playback reason without changing the stage");
        require (i18n::translate (pending.text, i18n::Language::japanese).contains (juce::String::fromUTF8 (ja)),
                 "the specific playback state reads in Japanese");
    }
    require (playbackWaitFor (true, false, false, 0) == PlaybackWait::unknown,
             "an unavailable host position is not evidence of stopped playback");
    require (playbackWaitFor (true, true, true, 0) == PlaybackWait::unknown,
             "live silent audio is not evidence of stopped POST");
}
}

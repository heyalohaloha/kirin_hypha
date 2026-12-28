#pragma once
#include "../src/HyphaLiveBlindComponent.h"

namespace hypha::tests
{
template <typename MakeTrial, typename Require>
void verifyBlindGuessRelisten (MakeTrial trial, Require require, const juce::File& preferenceFixture)
{
    // A settled new K revokes the old GUESS answer without changing the trial identity.
    for (bool candidate : { false, true })
    {
        auto old = trial (candidate, false, true, 3);
        live_blind_ui::Component scoped;
        scoped.setPreferenceFile (preferenceFixture); scoped.setGuessing (true);
        scoped.setState (old, true, 1.0f); scoped.onGuess (1);
        require (scoped.screen().guessAnswer == 1 && scoped.screen().revealEnabled, "old settled position accepts a GUESS answer");
        auto ended = old;
        ended.trial.active = false; // Native owner lost before the next paint.
        scoped.onPreferenceStatus = [&] { return ended; };
        scoped.onGuess (2);
        require (scoped.screen().guessAnswer == 1,
                 "a stale visible GUESS control cannot change the answer after the native trial ends");
        auto moved = old; moved.trial.answerPosition.host = 1; moved.trial.played = 0; moved.trial.needsRelisten = true;
        scoped.onPreferenceStatus = [&] { return moved; }; // latest state leads the GUI timer
        scoped.onGuess (2);
        require (scoped.screen().guessAnswer == 1, "a stale visible GUESS control cannot write for a different position");
        scoped.setState (moved, true, 1.0f); scoped.onGuess (2);
        require (!scoped.screen().guessOpen && scoped.screen().guessAnswer == 0 && !scoped.screen().revealEnabled,
                 "GUESS entry really closes during the settled-position relisten");
        moved.trial.needsRelisten = false; moved.trial.played = 3;
        scoped.setState (moved, true, 1.0f);
        require (scoped.screen().guessOpen && scoped.screen().guessAnswer == 0 && !scoped.screen().revealEnabled,
                 "fresh listening cannot reuse the old answer");
        scoped.onGuess (2);
        require (scoped.screen().guessAnswer == 2 && scoped.screen().revealEnabled, "only a fresh GUESS enables REVEAL");
    }
}
}

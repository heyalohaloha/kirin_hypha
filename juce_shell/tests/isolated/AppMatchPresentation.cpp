#include "../../src/app_compare/AppMatchStatusCopy.h"
#undef NDEBUG
#include <cassert>
#include <cstring>
#include <iostream>
using namespace hypha::app_compare;

int main()
{
    // A presentation-only check. These inputs dispatch no action or audio.
    assert (std::strcmp (waitingForDawOutputKey (DawPlaybackView::playing), "Waiting for DAW output") == 0);
    assert (std::strcmp (waitingForDawOutputKey (DawPlaybackView::stopped), "Start DAW playback.") == 0);
    assert (std::strcmp (waitingForDawOutputKey (DawPlaybackView::unknown), "Check DAW playback and output") == 0);
    PostAppSnapshot state;
    state.hostLive = true; state.generation = 17; state.phase = PostAppSnapshot::Phase::matching;
    unsigned checked = 0;
    for (bool daw : {false, true})
        for (bool app : {false, true})
            for (auto percent : {0, 50, 99})
            {
                state.dawSignal = daw; state.appSignal = app;
                state.matchPercent = static_cast<std::uint8_t> (percent);
                assert (matchDisplay (state) == MatchDisplay::notFinished);
                assert (matchDisplayHint (matchDisplay (state)) == nullptr);
                ++checked;
            }
    state.matchPercent = 100; state.phase = PostAppSnapshot::Phase::listening;
    for (bool daw : {false, true})
        for (bool app : {false, true})
        {
            state.dawSignal = daw; state.appSignal = app;
            assert (matchDisplay (state) == MatchDisplay::confirming); // percent alone never means matched
            ++checked;
        }
    state.originalWindowTicksPerSource = matchWindowTicks; state.initialAppGainKnown = true;
    state.hearingApp = true; state.appFrameReceived = true;
    for (bool daw : {false, true})
        for (bool app : {false, true})
        {
            state.dawSignal = daw; state.appSignal = app;
            const auto status = matchDisplay (state);
            if (daw && app) assert (status == MatchDisplay::current && matchDisplayHint (status) == nullptr);
            else {
                const auto* wanted = !daw && !app ? "Last match: no inputs"
                    : !daw ? "Last match: no DAW input" : "Last match: no APP input";
                assert (status != MatchDisplay::current && matchDisplayHint (status) != nullptr
                        && std::strcmp (matchDisplayHint (status), wanted) == 0);
            }
            ++checked;
        }
    for (auto guard : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9})
    {
        auto changed = state;
        switch (guard) {
            case 0: changed.hostLive = false; break;
            case 1: changed.twoMix = false; break;
            case 2: changed.awaitingAOutput = true; break;
            case 3: changed.directVolume = PostAppSnapshot::DirectVolume::handedOff; break;
            case 4: changed.generation = 0; break;
            case 5: changed.matchPaused = true; break;
            case 6: changed.originalWindowTicksPerSource = 99; break;
            case 7: changed.pendingReturnEpoch = 21; break; // no visual ✓ on pending return without the bool
            case 8: changed.phase = PostAppSnapshot::Phase::recovering; break;
            case 9: changed.directVolume = PostAppSnapshot::DirectVolume::unlowered; break;
        }
        assert (matchDisplay (changed) == MatchDisplay::confirming);
        ++checked;
    }
    for (auto guard : {0, 1, 2})
    {
        auto changed = state;
        if (guard == 0) changed.hearingApp = false; // deliberately listening to DAW
        if (guard == 1) changed.appFrameReceived = false; // no accepted current epoch
        if (guard == 2) changed.phase = PostAppSnapshot::Phase::matching; // requested, not heard
        const auto status = matchDisplay (changed);
        assert (status == (guard == 0 ? MatchDisplay::previousDawSelected : MatchDisplay::previousAppUnconfirmed));
        assert (std::strcmp (matchDisplayHint (status),
            guard == 0 ? "Last match kept: DAW" : "Last match: APP unconfirmed") == 0);
        ++checked;
    }
    assert (checked == 33);
    auto dawNoReceipt = state;
    dawNoReceipt.hearingApp = false;
    dawNoReceipt.appFrameReceived = false;
    assert (matchDisplay (dawNoReceipt) == MatchDisplay::previousAppUnconfirmed);
    // Windows Sonar reference path: a previously accepted match keeps
    // its measurement, but has no current check when playback hits silence.
    assert (matchDisplay (state) == MatchDisplay::current);
    auto running = state;
    running.appChosen = running.rematchMeasuring = true;
    running.rematchPercent = 87; // 100 DAW ticks and 74 APP ticks
    running.dawTicks = running.appTicks = running.rematchDawTicks = 100;
    running.rematchAppTicks = 74;
    assert (presentsAudibleApp (running) && matchDisplay (running) == MatchDisplay::current);
    assert (! matchAdvancing (running, DawPlaybackView::playing));
    assert (std::strcmp (matchRunningKey (running), "The level match is still running. Keep the app playing.") == 0);
    assert (std::strcmp (rematchStepKey (running, DawPlaybackView::playing),
                         "The app keeps playing at its present level while both are measured.") == 0);
    running.appChosen = running.hearingApp = false;
    assert (showingRematch (running) && ! presentsAudibleApp (running));
    assert (std::strcmp (rematchStepKey (running, DawPlaybackView::playing),
                         "Playback continues at the current level while both sources are measured.") == 0);
    running.appChosen = running.hearingApp = true;
    running.appSignal = false;
    assert (std::strcmp (rematchStepKey (running, DawPlaybackView::playing), "Play the app to continue matching.") == 0);
    auto sonar = state;
    sonar.dawSignal = false;
    assert (matchDisplay (sonar) == MatchDisplay::previousDawMissing);
    assert (std::strcmp (matchDisplayHint (matchDisplay (sonar)), "Last match: no DAW input") == 0);
    sonar.dawSignal = true; sonar.appFrameReceived = false;
    assert (matchDisplay (sonar) == MatchDisplay::previousAppUnconfirmed);
    sonar.appFrameReceived = true;
    assert (matchDisplay (sonar) == MatchDisplay::current);
    const auto completedTicks = sonar.originalWindowTicksPerSource;
    sonar.appOutputUnconfirmed = true;
    assert (matchDisplay (sonar) == MatchDisplay::previousAppUnconfirmed);
    assert (sonar.initialAppGainKnown && sonar.originalWindowTicksPerSource == completedTicks);
    sonar.hearingApp = false;
    assert (matchDisplay (sonar) == MatchDisplay::previousAppUnconfirmed);
    sonar.appOutputUnconfirmed = false;
    assert (matchDisplay (sonar) == MatchDisplay::previousDawSelected);
    sonar.hearingApp = true; sonar.localDawOutputPending = true;
    assert (matchDisplay (sonar) == MatchDisplay::confirming);
    std::cout << "Sonar transition: silence -> returned but no accepted APP -> current receipt: pass\n";
    std::cout << "APP current vs previous match: " << checked << " states pass\n";
}

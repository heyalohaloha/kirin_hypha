#include "../../src/app_compare/AppMatchStatusCopy.h"
#include <cstdlib>
#include <iostream>
#include <string_view>

using namespace hypha::app_compare;
using Snapshot = PostAppSnapshot;
using Phase = Snapshot::Phase;
using Daw = DawPlaybackView;
static std::string_view text (const char* p) { return p ? p : ""; }
static int count = 0;
static void check (bool condition, const char* caseName)
{
    if (! condition) { std::cerr << caseName << '\n'; std::exit (1); }
    ++count;
}

static Snapshot ready()
{
    Snapshot s;
    s.twoMix = s.hostLive = true;
    s.phase = Phase::ready;
    s.generation = 10;
    s.selectedPid = 17;
    return s;
}
static Snapshot progress (Snapshot s)
{
    s.phase = Phase::matching;
    s.matchPercent = 80;
    s.dawTicks = 80;
    return s;
}
static Snapshot rematching (Snapshot s)
{
    s.rematchMeasuring = true;
    s.rematchPercent = s.rematchDawTicks = s.rematchAppTicks = 80;
    return s;
}
static Snapshot complete (Snapshot s)
{
    s.phase = Phase::listening;
    s.matchPercent = 100;
    s.initialAppGainKnown = s.hostLive = true;
    s.originalWindowTicksPerSource = matchWindowTicks;
    return s;
}
int main()
{
    const char* daw = dawMatchInputKey (Daw::playing, false, 0);
    check (matchingWaitKey (matchAsk (false, false, Daw::playing), daw) == nullptr, "both heard: no missing-side title");
    check (text (matchingWaitKey (matchAsk (true, false, Daw::playing), daw)) == "No audio from %1", "only the app is silent");
    check (text (matchingWaitKey (matchAsk (false, true, Daw::playing), daw)) == "No DAW audio detected for matching", "only the DAW is silent");
    check (text (matchingWaitKey (matchAsk (true, true, Daw::playing), daw)) == "No audio from %1", "both silent while the DAW plays");
    check (text (matchingWaitKey (matchAsk (true, true, Daw::stopped), daw)) == "Play the DAW and %1", "both silent and stopped");
    check (text (dawMatchInputKey (Daw::stopped, false, 0)) == "Play the DAW", "stopped before measurement");
    check (text (dawMatchInputKey (Daw::stopped, false, 80)) == "Play the DAW", "old windows do not imply playback");
    check (text (dawMatchInputKey (Daw::playing, false, 0)) == "No DAW audio detected for matching", "playing but no useful DAW sound");
    check (text (dawMatchInputKey (Daw::playing, false, 80)) == "Try a clearer DAW passage", "observed quiet-loop symptom with 80 DAW windows");
    check (text (dawMatchInputKey (Daw::unknown, false, 80)) == "Check DAW playback and input", "no transport claim from historical windows");
    check (dawMatchInputKey (Daw::playing, true, 80) == nullptr, "usable signal suppresses advice");
    check (dawMatchInputKey (Daw::playing, false, 100) == nullptr, "completed input window must not be asked for more");

    // A completed match says nothing about what sounds now: matching again names the side that is silent.
    auto again = complete (progress (ready()));
    again.dawTicks = again.appTicks = 100; again.dawSignal = true; again.appSignal = false;
    check (matchAsk (again, Daw::playing) == MatchAsk::app, "matching again: only the app is silent");
    again.dawSignal = false; again.appSignal = true;
    check (matchAsk (again, Daw::playing) == MatchAsk::daw, "matching again: only the DAW is silent");
    again.dawSignal = true;
    check (matchAsk (again, Daw::playing) == MatchAsk::none, "matching again: both sound");
    again.matchPercent = 99; again.dawSignal = again.appSignal = false;
    check (matchAsk (again, Daw::playing) == MatchAsk::app, "collected but not accepted: with both silent the app is asked");
    again.dawSignal = true;
    check (matchAsk (again, Daw::playing) == MatchAsk::none, "collected but not accepted: it is tried again with whatever sounds");
    again = rematching (complete (again));
    check (matchAsk (again, Daw::playing) == MatchAsk::app, "a rematch ends only while the app sounds, so the app is asked");
    check (asksApp (MatchAsk::app) && asksApp (MatchAsk::both) && ! asksApp (MatchAsk::daw) && ! asksApp (MatchAsk::none),
           "the app is asked only when it is named");

    const auto chosen = ready();
    const auto measuring = progress (chosen);
    const auto finished = complete (measuring);
    AppMatchStatusCopy copy;
    const auto key = [&] { return text (copy.completedKey()); };
    copy.observe (finished);
    check (key() == "Level match complete", "a reopened editor cannot infer that the result was initial");
    copy.observe (Snapshot {});
    copy.observe (chosen);
    copy.observe (measuring);
    copy.observe (finished);
    check (key() == "Level match complete", "completed APP220 first match uses a result label, not an initial-match prompt");
    copy.rematchRequested (finished, finished.generation, finished.selectedPid);
    copy.observe (finished);
    check (key() == "Level match complete", "accepted request and an unchanged old result are not a completed rematch");
    copy.observe (rematching (finished));
    check (key() == "Level match complete", "standing 100 percent cannot finish an open press");
    auto percentOnly = finished;
    percentOnly.originalWindowTicksPerSource = 0;
    copy.observe (percentOnly);
    check (key() == "Level match complete", "100 percent without completed windows does not establish rematch");
    auto replacement = finished;
    replacement.rematchFinished = true;
    copy.observe (replacement);
    check (key() == "Level rematch complete", "accepted rematch -> progress -> complete");

    auto another = finished;
    another.selectedPid = 18;
    copy.observe (another);
    check (key() == "Level match complete", "different app does not inherit rematch provenance");
    copy.rematchRequested (another, finished.generation, finished.selectedPid);
    copy.observe (rematching (another));
    copy.observe (another);
    check (key() == "Level match complete", "unrelated request does not affect this displayed app");
    copy.rematchRequested (another, another.generation, another.selectedPid);
    copy.observe (rematching (another));
    another.generation++;
    copy.observe (another);
    check (key() == "Level match complete", "a different comparison does not inherit the label");
    copy.rematchRequested (another, another.generation, another.selectedPid);
    copy.observe (rematching (another));
    auto pendingReturn = another;
    pendingReturn.localDawOutputPending = true;
    copy.observe (pendingReturn);
    copy.observe (another);
    check (key() == "Level match complete", "return interrupts the in-flight label without inventing rematch completion");
    // A rematch pressed over a silent DAW: the DAW starts, and the page is drawn before its first interval is accepted.
    // The press still stands, so the rematch that follows is told as one. Only a wait that has ended without it is a cancel.
    for (const bool cancelled : { false, true })
    {
        copy.observe (Snapshot {}); copy.observe (chosen); copy.observe (measuring); copy.observe (finished);
        copy.rematchRequested (finished, finished.generation, finished.selectedPid);
        auto waits = finished;
        waits.rematchQueued = waits.rematchWaitsForDaw = true;
        copy.observe (waits);
        waits.rematchWaitsForDaw = false; waits.dawSignal = true; // it sounds, and is still queued
        copy.observe (waits);
        // The percentage was read just before the first interval was accepted: that is no cancel.
        copy.observe (finished);
        auto ended = finished;
        (cancelled ? ended.rematchCancelled : ended.rematchFinished) = true;
        copy.observe (rematching (finished));
        copy.observe (ended);
        check (key() == (cancelled ? "Level match complete" : "Level rematch complete"), "a waiting rematch ends as what it became");
        ended.dawSignal = ended.appSignal = ended.appFrameReceived = ended.hearingApp = true; // the App is what is heard
        check (copy.currentAmount (ended).key != nullptr, "and the amount in use is told");
    }
    // Left for the DAW between the end of the measurement and the next look at it: told once the App is heard again.
    // On the way nothing is said about the press, and the percentage may still be the one from before the end.
    // look 0: the first match. 1: a rematch whose measurement was seen. 2: one that ended before it was seen at all.
    for (const int look : { 0, 1, 2 }) for (const bool late : { false, true })
    {
        const bool rematch = look != 0;
        copy.observe (Snapshot {}); copy.observe (chosen); copy.observe (measuring);
        if (rematch) { copy.observe (finished); copy.rematchRequested (finished, finished.generation, finished.selectedPid); }
        if (look == 1) copy.observe (rematching (finished));
        auto leaving = late ? (rematch ? rematching (finished) : measuring) : finished; leaving.localDawOutputPending = true;
        copy.observe (leaving);
        auto back = finished; back.rematchFinished = rematch;
        back.dawSignal = back.appSignal = back.appFrameReceived = back.hearingApp = true;
        copy.observe (back);
        check (copy.currentAmount (back).key != nullptr && key() == (rematch ? "Level rematch complete" : "Level match complete"),
               "the new amount is told after the way back");
    }
    // The product starts to measure as the app is chosen, and no page sees the choice alone: the amount is still told.
    // A page opened while a rematch is measured has not seen the press: it names no result of its own.
    for (const int rematch : { 0, 1, 2 }) // 2: it ends between the percentage and the state of the press
    {
        copy.observe (Snapshot {});
        auto seen = rematch == 1 ? rematching (finished) : rematch == 2 ? replacement : measuring;
        copy.observe (seen);
        auto done = finished; done.dawSignal = done.appSignal = done.appFrameReceived = done.hearingApp = true;
        copy.observe (done);
        check ((copy.currentAmount (done).key != nullptr) == (rematch == 0), "the first match tells its amount without a look at the choice");
    }
    // DAW cancels only the new measurement. The last accepted amount returns without another first match.
    copy.observe (Snapshot {}); copy.observe (chosen); copy.observe (measuring); copy.observe (finished);
    copy.rematchRequested (finished, finished.generation, finished.selectedPid);
    copy.observe (rematching (finished));
    auto after = finished; after.rematchCancelled = true;
    after.dawSignal = after.appSignal = after.appFrameReceived = after.hearingApp = true;
    copy.observe (after);
    check (copy.currentAmount (after).key != nullptr && key() == "Level match complete", "DAW kept the standing amount");
    // A cancelled first match does start over.
    copy.observe (Snapshot {}); copy.observe (measuring);
    auto paused = measuring; paused.matchPaused = true; copy.observe (paused);
    after.rematchCancelled = false;
    copy.observe (measuring); copy.observe (after);
    check (copy.currentAmount (after).key != nullptr, "a match measured again after the DAW tells its amount");
    // Finished between two looks: still told as a rematch.
    copy.observe (Snapshot {}); copy.observe (chosen); copy.observe (measuring); copy.observe (finished);
    copy.rematchRequested (finished, finished.generation, finished.selectedPid);
    auto unseen = finished; unseen.rematchFinished = true;
    copy.observe (unseen);
    check (key() == "Level rematch complete", "a rematch that ended unseen is told as one");
    if (count != 45) { std::cerr << count << " checks\n"; return 1; }
    std::cout << "APP match status copy: " << count << "/45 PASS\n";
}

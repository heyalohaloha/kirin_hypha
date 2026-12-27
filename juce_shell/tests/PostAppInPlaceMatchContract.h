#pragma once
#include "../src/app_compare/PostAppInPlaceMatch.h"
namespace hypha::tests::app_ref
{
inline bool currentInPlaceMatchOffers()
{
    using namespace app_compare;
    using Phase = PostAppSnapshot::Phase;
    using Menu = CompareMenuAction;
    PostAppSnapshot snap;
    snap.phase = Phase::listening;
    snap.generation = 19; snap.selectedPid = 49; snap.matchPercent = 100;
    snap.hostLive = snap.appFrameReceived = snap.appSignal = snap.dawSignal = true;
    if (compareMenuAction (snap, 4, 19, 49) != Menu::matchCurrent
        || compareMenuAction (snap, 1, 19, 49) != Menu::chooseDifferent
        || compareMenuAction (snap, 2, 19, 49) != Menu::end
        || compareMenuAction (snap, 0, 19, 49) != Menu::none
        || compareMenuAction (snap, 3, 19, 49) != Menu::none
        || compareMenuAction (snap, 4, 18, 49) != Menu::none
        || compareMenuAction (snap, 4, 19, 48) != Menu::none
        || compareMenuAction (snap, 1, 19, 48) != Menu::none
        || compareMenuAction (snap, 2, 19, 48) != Menu::end) return false;
    auto quiet = snap; // one DAW block below the sign's line does not withdraw matching again
    quiet.dawSignal = false;
    if (compareMenuAction (quiet, 4, 19, 49) != Menu::matchCurrent) return false;
    for (int missing = 0; missing < 11; ++missing)
    {
        auto current = snap;
        switch (missing)
        {
            case 0: current.appFrameReceived = false; break;
            case 1: current.appSignal = false; break;
            case 2: current.selectedPid = 0; break;
            case 3: current.pendingReturnEpoch = 19; break;
            case 4: current.matchPercent = 99; break;
            case 5: current.phase = Phase::choosing; break;
            case 6: current.twoMix = false; break;
            case 7: current.hostLive = false; break;
            case 8: current.rematchWaitsForDaw = true; break; // already pressed, waiting for the DAW
            case 9: current.rematchQueued = true; break; // already pressed, and the DAW sounds: its first interval is on its way
            case 10: current.rematchMeasuring = true; break; // already measured behind what is heard
        }
        if (compareMenuAction (current, 4, 19, 49) != Menu::none) return false;
    }
    auto track = snap;
    track.twoMix = false;
    if (compareMenuAction (track, 2, 19, 49) != Menu::end
        || compareMenuAction (track, 2, 18, 49) != Menu::none
        || compareMenuAction (track, 1, 19, 49) != Menu::none
        || compareMenuAction (track, 4, 19, 49) != Menu::none) return false;
    track.phase = Phase::idle;
    if (compareMenuAction (track, 2, 19, 49) != Menu::none) return false;
    // Seven start projections, every sequence length 0..5. Actual menu helper
    // invoked at each step; not an OS/worker/audio transition verification.
    const Phase phases[] {Phase::idle, Phase::choosing, Phase::matching, Phase::listening,
                          Phase::ready, Phase::recovering, Phase::unavailable};
    unsigned sequences = 0;
    for (auto phase : phases)
    {
        const int items[] {1, 0, 4, 2, 2};
        for (unsigned length = 0, limit = 1; length <= 5; ++length, limit *= 5)
            for (unsigned code = 0; code < limit; ++code)
            {
                auto now = snap;
                now.phase = phase;
                unsigned digits = code;
                for (unsigned tick = 0; tick < length; ++tick, digits /= 5)
                {
                    const int item = items[digits % 5];
                    auto actual = compareMenuAction (now, item, 19, 49);
                    if (compareMenuAction (now, item, 18, 49) != Menu::none
                        || compareMenuAction (now, 1, 19, 48) != Menu::none
                        || (item == 0 && actual != Menu::none)) return false;
                    if (actual == Menu::end) now.phase = Phase::idle;
                    if (actual == Menu::chooseDifferent) now.phase = Phase::choosing;
                    if (actual == Menu::matchCurrent && ! offersInPlaceMatch (now)) return false;
                }
                ++sequences;
            }
    }
    if (sequences != 27342) return false;
    using Turn = ExistingMatchTurn::Phase;
    ExistingMatchTurn turn;
    const auto is = [&turn] (std::uint64_t route, unsigned press, Turn phase, unsigned pair)
    { const auto now = turn.view (route); return now.press == press && now.phase == phase && now.pairOf() == pair; };
    if (! turn.begin (19) || turn.begin (19) || ! is (19, 1, Turn::waiting, 1) || ! is (18, 0, Turn::none, 0)) return false;
    if (turn.commit (18, 1) || turn.commit (19, 2) || turn.cancel (18) || ! is (19, 1, Turn::waiting, 1)) return false;
    // The DAW button first: that press can no longer discard the standing match, and the next one is another press.
    if (! turn.cancel (19) || turn.cancel (19) || turn.commit (19, 1) || ! is (19, 1, Turn::cancelled, 0)) return false;
    if (! turn.begin (19) || turn.commit (19, 1) || ! is (19, 2, Turn::waiting, 2)) return false;
    // The first interval first: no other press takes its place. Cancelled before the end, its match is not used.
    if (! turn.commit (19, 2) || turn.begin (19) || ! is (19, 2, Turn::measuring, 2)) return false;
    if (! turn.cancel (19) || turn.cancel (19) || turn.finish (19, 2) || ! is (19, 2, Turn::cancelled, 0)) return false;
    for (const bool measured : { false, true }) // left while it waited, and while it was measured
    {
        const unsigned press = measured ? 4 : 3;
        if (! turn.begin (19) || (measured && ! turn.commit (19, press))) return false;
        turn.leave();
        if (turn.finish (19, press) || ! is (19, press, Turn::cancelled, 0)) return false;
    }
    if (! turn.begin (19) || ! turn.commit (19, 5) || turn.finish (18, 5) || turn.finish (19, 4)
        || ! is (19, 5, Turn::measuring, 5) || ! turn.finish (19, 5)) return false;
    turn.leave();
    if (! is (19, 5, Turn::finished, 0)) return false; // a finished match is not given up
    turn.reset();
    return is (19, 0, Turn::none, 0) && turn.begin (20) && is (20, 6, Turn::waiting, 6) && is (19, 0, Turn::none, 0);
}
}

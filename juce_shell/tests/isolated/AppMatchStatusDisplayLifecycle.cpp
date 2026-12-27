#include "../../src/app_compare/AppMatchStatusCopy.h"
#include "../../src/app_compare/PostAppOutputHold.h"
#include <cstdlib>
#include <iostream>
#include <string_view>

using namespace hypha::app_compare;
using S = PostAppSnapshot;
using Phase = S::Phase;
static int checked = 0;
static void check (const AppMatchStatusCopy& copy, std::string_view wanted, const char* reason)
{
    if (wanted != copy.completedKey()) { std::cerr << reason << '\n'; std::exit(1); }
    ++checked;
}
static S completed()
{
    S s;
    s.twoMix = s.hostLive = true;
    s.phase = Phase::listening;
    s.generation = 32;
    s.selectedPid = 15;
    s.matchPercent = 100;
    s.initialAppGainKnown = true;
    s.originalWindowTicksPerSource = matchWindowTicks;
    return s;
}
static AppMatchStatusCopy completedRematch (S s)
{
    AppMatchStatusCopy copy;
    copy.observe (s);
    copy.rematchRequested (s, s.generation, s.selectedPid);
    auto running = s;
    running.rematchMeasuring = true;
    running.rematchPercent = 37;
    copy.observe (running);
    auto finished = s;
    finished.rematchFinished = true;
    copy.observe (finished);
    return copy;
}
int main()
{
    static_assert (PostAppOutputHold::holdNanos == 400'000'000);
    PostAppOutputHold hold;
    PostAppOutputHold::Facts facts { true, true, true, true, 1, 1 };
    if (! hold.observe (facts, 100).heard) return 1;
    facts.heard = facts.signal = false;
    const auto missing = hold.observe (facts, 100 + 1'333'333); // one 64-frame callback at 48 kHz
    if (! missing.heard || ! missing.signal) return 1;
    facts.heard = facts.signal = true;
    if (! hold.observe (facts, 100 + 2'666'666).heard) return 1;
    facts.heard = facts.signal = false;
    const auto held = hold.observe (facts, 100 + 2'666'666 + PostAppOutputHold::holdNanos - 1);
    if (! held.heard || ! held.signal) return 1;
    if (hold.observe (facts, 100 + 2'666'666 + PostAppOutputHold::holdNanos).heard) return 1;
    facts.heard = facts.signal = true;
    if (! hold.observe (facts, 500000000).heard) return 1;
    facts.format++;
    facts.heard = false;
    if (hold.observe (facts, 500000001).heard) return 1;
    for (int reason = 0; reason < 4; ++reason)
    {
        PostAppOutputHold::Facts live { true, true, true, true, 1, 1 };
        if (! hold.observe (live, 900).heard) return 1;
        live.heard = false;
        if (reason == 0) live.chosen = false;
        if (reason == 1) live.live = false;
        if (reason == 2) ++live.generation;
        if (hold.observe (live, reason == 3 ? 899 : 901).heard) return 1;
    }
    const auto s = completed();
    auto copy = completedRematch (s);
    // Cancelling a replacement is modelled only as the previous display
    // observation being delivered again: no chooser/input/control simulated.
    auto picking = s;
    picking.phase = Phase::choosing;
    copy.observe (picking);
    copy.observe (s);
    check (copy, "Level rematch complete", "cancelling a new choice must not erase the previously shown completed rematch");
    copy.observe (s);
    check (copy, "Level rematch complete", "a normal repaint (including language change) must not reinterpret the semantic label");

    for (const auto phase : {Phase::idle, Phase::hidden, Phase::recovering, Phase::unavailable})
    {
        auto gone = s;
        gone.phase = phase;
        auto screen = completedRematch (s);
        screen.observe (gone);
        check (screen, "Level match complete", "a retired label cannot survive an ended/inactive visible state");
        screen.observe (s); // deliberately repeat same numeric selection after the UI boundary
        check (screen, "Level match complete", "reopening without current history is neutral even if numeric label inputs look familiar");
    }

    copy = completedRematch (s);
    auto track = s;
    track.twoMix = false;
    copy.observe (track);
    copy.observe (s);
    check (copy, "Level match complete", "leaving ordinary 2MIX clears the previous result wording in the editor");

    copy = completedRematch (s);
    auto newComparison = s;
    newComparison.phase = Phase::ready;
    newComparison.matchPercent = 0;
    newComparison.originalWindowTicksPerSource = 0;
    newComparison.generation++;
    copy.observe (newComparison);
    // Re-selecting the same app afresh is not the old rematch.
    check (copy, "Level match complete", "fresh selection must not repeat the old rematch label");
    return checked == 12 ? (std::cout << "N1596 lifecycle fixtures " << checked << "/12 PASS\n", 0) : 1;
}

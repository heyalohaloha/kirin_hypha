#pragma once
#include "AppCompareRefFixture.h"
#include <algorithm>
#include <cmath>
#include "../src/app_compare/PostAppMatch.h"

namespace hypha::tests::app_ref
{
// A rematch never takes away what is heard: the standing match plays while the next one waits for the DAW, and while
// it is measured. ending 0: the DAW sounds. 1: the DAW button. 2: another app. 3: pressed while the
// DAW is what is heard, then the DAW button: the wait ends and nothing else changes. 4: the App plays its ten seconds
// while the DAW is silent, and its own volume goes up by 6 dB before the DAW sounds. 5: cancelled and pressed again at once.
// 6 to 8: as 4, but the measurement has begun. 6: both are paused for the change. 7: the DAW goes on and completes its ten
// seconds within three of the App's pause. 8: the page is left for four seconds, so the pause is not seen at all. 9: half
// a second of it is seen and two seconds are not. 10: the page is left while it waits, in the middle of an interval.
// 11: it is left in the middle of an interval the App sounded in, and the App is silent after the way back.
// 12: as 0, then the DAW button while it is measured.
inline bool rematchWaitKeepsTheStandingMatch()
{
    using namespace hypha::app_compare;
    constexpr auto normal = RefOutput::Callback {true, false, false, false, false, 0};
    constexpr int block = frames * 2;
    for (int ending = 0; ending < 13; ++ending)
    {
        appToneLevel = 0.08f;
        RefOutput route;
        if (! route.armQuiescent ({identity, 48000, 1, stereo, 100000000}, epoch, true)) return false;
        std::array<float, block> l {}, r {};
        float* pcm[] {l.data(), r.data()};
        std::uint64_t tick = 1000000000, first = 0, seq = 1, played = 0;
        bool heard = false;
        const auto run = [&] (float daw, bool begin = false)
        {
            for (int i = 0; i < block; ++i)
                l[i] = r[i] = daw * std::sin (6.283185307179586f * float ((first + i) % 96u) / 96.f);
            const auto now = tick;
            if (! pushSized (route, seq++, first, now, block, 0, 0, false, begin, true)) return false;
            tick += 2666667;
            first += block;
            played = now;
            route.noteDAW (pcm, 2, block, true); // the DAW's own block, before the App takes its place
            if (! begin) heard = route.render (pcm, 2, block, 48000, now, normal, [] {});
            return true;
        };
        route.chooseApp (true);
        if (! run (0.2f, true)) return false;
        route.select (true);
        PostAppMatch worker (epoch, {});
        auto result = PostAppMatch::Result::pending;
        for (int i = 0; i < 4000 && result == PostAppMatch::Result::pending; ++i)
        {
            if (! run (0.2f)) return false;
            result = worker.service (route, {});
        }
        for (int i = 0; i < 20 && ! heard; ++i)
            if (! run (0.2f)) return false;
        if (result != PostAppMatch::Result::matched || ! heard || route.matchPercent() != 100) return false;
        if (ending == 3)
        {
            route.chooseApp (false);
            for (int i = 0; i < 40; ++i)
            { if (! run (0.2f)) return false; (void) worker.service (route, {}); }
            if (route.cancelWaitingMatch (epoch)) return false; // nothing waits yet
        }
        const auto standing = route.initialMatchDisplay (epoch);
        if (! standing.known || ! route.requestExistingMatch (epoch, played + 1)) return false;
        const auto kept = [&]
        {
            const auto now = route.initialMatchDisplay (epoch);
            return route.matchPercent() == 100 && now.known && now.baseGainDb == standing.baseGainDb;
        };
        // One second of a stopped DAW, then one of a DAW that sounds but is too quiet to count: nothing is discarded, what
        // was heard is still what plays, and the page can tell the two apart.
        for (int i = 0; i < 750; ++i)
        {
            const bool faint = i >= 375;
            if (! run (faint ? 0.0002f : 0.f)) return false;
            (void) worker.service (route, {});
            if (! kept() || ! route.rematchWaits (epoch) || route.inPlaceMatchIncomplete (epoch) || heard != (ending != 3)) return false;
            if (heard && std::all_of (l.begin(), l.end(), [] (float x) { return x == 0.f; })) return false;
            const auto sides = route.pairedSignals (epoch);
            if (i % 375 > 80 && (sides == 0 || (sides & 1u) != 0 || (sides & 2u) == 0)) return false; // DAW not counted, App counted
        }
        if (route.pairedSignals() != 0 && ending == 3) return false; // only the comparison that waits is answered
        if (ending == 1) route.chooseApp (false);
        if (ending == 2) route.chooseDifferentApp();
        if (ending == 3 && (! route.cancelWaitingMatch (epoch) || route.cancelWaitingMatch (epoch))) return false;
        PostAppMatch::Clock::time_point at {};
        const auto play = [&] (int blocks, float daw) // of 2.67 ms
        {
            for (int i = 0; i < blocks; ++i)
            {
                if (ending == 9 || ending == 11) at += std::chrono::microseconds (2667);
                if (! run (daw)) return false;
                if (worker.service (route, at) != PostAppMatch::Result::matched) return false; // a match stands all the time
            }
            return true;
        };
        const auto leaveThePage = [&] (int seconds)
        {
            route.setMatchViewPresented (false, nullptr);
            if (! play (1, 0.2f)) return false;
            at += std::chrono::seconds (seconds);
            appToneLevel = ending == 11 ? 0.f : 0.16f;
            if (! play (1, 0.2f)) return false;
            route.setMatchViewPresented (true, &route);
            return true;
        };
        if (ending == 10)
        {
            // Half of a 100 ms interval is collected. After the way back a whole new one is needed to end the wait.
            if (! play (18, 0.f) || ! leaveThePage (4) || ! play (24, 0.2f) || ! route.rematchWaits (epoch) || ! kept()) return false;
            appToneLevel = 0.08f;
        }
        if (ending == 4 || (ending >= 6 && ending != 10 && ending != 12))
        {
            constexpr int both[] { 0, 375, 3000, 3500, 3000 }, appAlone[] { 4000, 4000, 900, 0, 900 };
            const int form = ending == 4 ? 0 : ending == 11 ? 4 : ending - 5;
            if (! play (both[form], 0.2f) || ! play (appAlone[form], 0.f)) return false;
            if (ending == 4 ? ! kept() || ! route.rematchWaits (epoch)
                            : route.rematchWaits (epoch) || (ending != 8 && route.rematchProgress (epoch).appTicks != matchWindowTicks)) return false;
            if (ending >= 8)
            {
                if (route.rematchProgress (epoch).appTicks < 80) return false;
                appToneLevel = ending == 9 ? 0.f : appToneLevel;
                if (ending == 9 && (! play (188, 0.2f) || ! route.inPlaceMatchIncomplete (epoch) || route.rematchProgress (epoch).appTicks != matchWindowTicks)) return false;
                if (ending == 11 && ! play (18, 0.2f)) return false;
                if (! leaveThePage (ending == 8 ? 4 : 2) || ! play (ending == 11 ? 560 : 80, 0.2f) || route.rematchProgress (epoch).appTicks > 3) return false;
            }
            // The App is turned up in a silent part. The DAW alone completes nothing: what the App played before is over.
            appToneLevel = 0.f;
            if (ending == 6 && (! play (1200, 0.f) || route.rematchProgress (epoch).appTicks != 0)) return false;
            if (! play (4500, 0.2f)) return false;
            if (! route.inPlaceMatchIncomplete (epoch) || route.rematchProgress (epoch).dawTicks != matchWindowTicks
                || route.rematchProgress (epoch).appTicks > 1 || ! kept()) return false;
            // The DAW is 6 dB softer by the time the App sounds: its latest ten seconds count, not the first ones.
            appToneLevel = 0.16f;
            for (int i = 0; i < 4500 && route.rematchTurn (epoch).phase != ExistingMatchTurn::Phase::finished; ++i)
            { if (! kept() || ! play (1, 0.1f) || ! heard) return false; }
            appToneLevel = 0.08f;
            // Matched with the level the App has now. The one from before the change would play 6 dB too loud.
            const auto now = route.initialMatchDisplay (epoch);
            if (! now.known || std::abs (now.baseGainDb - standing.baseGainDb + 12.04f) > 0.15f
                || route.rematchTurn (epoch).phase != ExistingMatchTurn::Phase::finished) return false;
            continue;
        }
        if (ending == 5 && (! route.cancelWaitingMatch (epoch) || ! route.requestExistingMatch (epoch, played + 1))) return false;
        if (ending == 1 || ending == 2 || ending == 3)
        {
            if (! run (0.2f) || worker.service (route, {}) != PostAppMatch::Result::matched
                || route.rematchWaits (epoch) || route.matchPercent() != 100) return false;
            if ((ending == 1 || ending == 3) && ! kept()) return false;
            continue;
        }
        for (int i = 0; i < 80 && route.rematchWaits (epoch); ++i)
        {
            if (! run (0.2f)) return false;
            (void) worker.service (route, {});
        }
        // Counting starts, for both sides. The App goes on playing at its old level.
        if (route.rematchWaits (epoch) || ! route.inPlaceMatchIncomplete (epoch) || ! kept() || ! heard
            || route.rematchProgress (epoch).dawTicks != 1 || route.rematchProgress (epoch).appTicks > 1
            || route.rematchProgress (epoch).percent >= 50) return false;
        const auto silentBlock = [&] { return std::all_of (l.begin(), l.end(), [] (float x) { return x == 0.f; }); };
        appToneLevel = 0.16f; // the App is 6 dB louder from here on: the new match is 6 dB lower
        const int blocks = ending == 12 ? 1500 : 4500;
        for (int i = 0; i < blocks && route.inPlaceMatchIncomplete (epoch); ++i)
        {
            if (! kept() || ! run (0.2f) || worker.service (route, {}) != PostAppMatch::Result::matched
                || ! heard || silentBlock()) return false;
        }
        if (ending == 12)
        {
            if (! route.inPlaceMatchIncomplete (epoch)) return false;
            route.chooseApp (false);
            if (! run (0.2f) || worker.service (route, {}) != PostAppMatch::Result::matched || route.mustRestartMatch()
                || ! kept() || route.rematchTurn (epoch).phase != ExistingMatchTurn::Phase::cancelled) return false;
            appToneLevel = 0.08f;
            continue;
        }
        const auto fresh = route.initialMatchDisplay (epoch);
        if (route.rematchTurn (epoch).phase != ExistingMatchTurn::Phase::finished || ! fresh.known
            || std::abs (fresh.baseGainDb - standing.baseGainDb + 6.02f) > 0.15f) return false;
        // The level glides to it: neither a step nor a block of the DAW in between.
        float before = 0.f, after = 0.f;
        for (float x : l) before = std::max (before, std::abs (x));
        for (int i = 0; i < 150; ++i)
        {
            if (! run (0.2f) || ! heard || silentBlock()) return false;
            after = 0.f;
            for (float x : l) after = std::max (after, std::abs (x));
            if (after > before * 1.02f || after < before * 0.94f) return false;
            before = after;
        }
        const float wanted = 0.16f * std::pow (10.f, fresh.baseGainDb / 20.f);
        if (std::abs (after - wanted) > wanted * 0.02f) return false;
        appToneLevel = 0.08f;
    }
    return true;
}
}

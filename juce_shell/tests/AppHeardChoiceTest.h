#pragma once
// Included by AppCompareSwitchFixture.h: what POST plays while the App stays the user's choice, and what the level
// match does with what it hears around that. Every case here once played the DAW, or the App at a wrong level.
#include "AppCompareRefFixture.h"
#include "../src/app_compare/PostAppMatch.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>

namespace hypha::tests::app_ref::heardChoice
{
using R = app_compare::RefOutput;
using Match = app_compare::PostAppMatch;
inline constexpr int size = frames * 2; // 2.67 ms
inline constexpr R::Callback playing {true, false, false, false, false, 0}, bypassed {true, false, true, false, false, 0};

// One POST with its match worker: a DAW tone, and the App's own tone where it is fed.
struct Rig
{
    std::unique_ptr<R> route = std::make_unique<R>();
    Match worker {epoch, {}};
    std::array<float, size> l {}, r {}, dawL {};
    float* pcm[2] {l.data(), r.data()};
    std::uint64_t tick = 1000000000, first = 0, seq = 1, turn = 0;
    Match::Result result = Match::Result::pending;
    bool rendered = false;

    ~Rig() { appToneLevel = 0.08f; }
    bool arm()
    {
        if (! route->armQuiescent ({identity, 48000, 1, stereo, 100000000}, epoch, true)) return false;
        route->chooseApp (true);
        return block (0.2f, 0.08f, playing, true);
    }
    // app < 0: nothing arrives from it.
    bool block (float daw, float app, R::Callback facts = playing, bool begin = false)
    {
        for (int i = 0; i < size; ++i)
            l[i] = r[i] = dawL[i] = daw * std::sin (6.283185307179586f * float ((turn * size + i) % 48u) / 48.f);
        const auto now = tick;
        if (app >= 0)
        {
            appToneLevel = app;
            if (! pushSized (*route, seq++, first, now, size, 0, 0, false, begin, true)) return false;
            first += size;
        }
        tick += 2666667;
        ++turn;
        route->noteDAW (pcm, 2, size, true);
        rendered = ! begin && route->render (pcm, 2, size, 48000, now, facts, [] {});
        return true;
    }
    bool run (int blocks, float daw, float app, R::Callback facts = playing)
    {
        for (int i = 0; i < blocks; ++i)
        {
            if (! block (daw, app, facts)) return false;
            result = worker.service (*route, Match::Clock::time_point {} + std::chrono::microseconds (2667 * turn));
        }
        return true;
    }
    bool seconds (double s, float daw, float app) { return run (static_cast<int> (s * 375), daw, app); }
    bool plays (float level) const
    { return std::all_of (l.begin(), l.end(), [&] (float x) { return std::abs (x) <= level; }); }
    float top() const { float t = 0; for (float x : l) t = std::max (t, std::abs (x)); return t; }
    bool dawExact() const { return l == dawL; }
    bool silent() const { return plays (0.f); }
    // Both sides heard together until the first match stands and the App is what plays.
    bool matched()
    {
        if (! arm()) return false;
        route->select (true);
        for (int i = 0; i < 12 && result != Match::Result::matched; ++i) if (! seconds (1, 0.2f, 0.08f)) return false;
        return result == Match::Result::matched && seconds (1, 0.2f, 0.08f) && rendered && std::abs (top() - 0.2f) < 0.004f;
    }
};

// Bypass and an offline moment play the DAW and only that. The App is the choice all the while: when it is not there
// afterwards, the DAW goes down into silence within 5 ms and never comes up by itself.
inline bool afterBypassTheDawStaysAway()
{
    Rig rig;
    if (! rig.matched() || ! rig.run (40, 0.2f, 0.08f, bypassed) || ! rig.dawExact()) return false;
    if (! rig.block (0.2f, -1) || ! rig.rendered || rig.dawExact() || std::abs (rig.l[size - 1]) > 0.2f) return false;
    for (int i = 1; i < size; ++i)
        if (std::abs (rig.l[i] - rig.l[i - 1]) > 0.2f * 0.131f + 0.2f / 200) return false; // no step into it
    if (! rig.run (3, 0.2f, -1)) return false;
    for (int i = 0; i < 400; ++i) if (! rig.block (0.2f, -1) || ! rig.silent() || ! rig.rendered) return false;
    return rig.run (80, 0.2f, 0.08f) && std::abs (rig.top() - 0.2f) < 0.004f; // and the App comes back
}

// Chosen but never heard: the DAW goes on, also when the App's first block went into the delay line and no more came.
inline bool notHeardYetStaysOnTheDaw()
{
    for (const bool pressedAgain : { false, true })
    {
        Rig rig;
        if (! rig.matched()) return false;
        rig.route->select (false);
        if (! rig.run (8, 0.2f, 0.08f) || ! rig.dawExact()) return false;
        rig.route->select (true);
        if (pressedAgain && ! rig.block (0.2f, 0.08f)) return false; // 128 frames: less than the 5 ms of the delay line
        for (int i = 0; i < 100; ++i) if (! rig.block (0.2f, -1) || ! rig.dawExact()) return false;
    }
    return true;
}

// Another caller holds the output for one block: the DAW does not slip through.
inline bool aBusyOutputIsSilent()
{
    Rig rig;
    if (! rig.matched() || ! rig.block (0.2f, 0.08f)) return false;
    std::array<float, size> a {}, b {};
    a.fill (0.5f); b.fill (0.5f);
    float* other[] {a.data(), b.data()};
    bool inner = false;
    if (! pushSized (*rig.route, rig.seq++, rig.first, rig.tick, size, 0, 0, false, false, true)) return false;
    rig.first += size;
    (void) rig.route->render (rig.pcm, 2, size, 48000, rig.tick, playing,
        [&] { inner = rig.route->render (other, 2, size, 48000, rig.tick, playing, [] {}); });
    return inner && std::all_of (a.begin(), a.end(), [] (float x) { return x == 0.f; }) && a == b
        && rig.run (80, 0.2f, 0.08f) && std::abs (rig.top() - 0.2f) < 0.004f;
}

// Before the first match: the App plays its ten seconds over a stopped DAW, is paused and turned up by 6 dB, then
// both play. The match is made with the level the App has now.
inline bool theFirstMatchForgetsAPausedApp()
{
    Rig rig;
    if (! rig.arm()) return false;
    rig.route->select (true);
    if (! rig.seconds (12, 0.f, 0.08f) || rig.result != Match::Result::pending) return false;
    if (! rig.seconds (4, 0.f, 0.f) || ! rig.seconds (12, 0.2f, 0.16f) || rig.result != Match::Result::matched) return false;
    return std::abs (rig.route->initialMatchDisplay (epoch).baseGainDb - 20 * std::log10 (0.2f / 0.16f)) < 0.1f
        && rig.seconds (1, 0.2f, 0.16f) && std::abs (rig.top() - 0.2f) < 0.004f;
}

// The DAW stands still. The App goes on to a much louder place: it is turned down against the DAW's last level. A
// quieter place never turns it up. The page keeps the numbers of the match itself.
inline bool aStoppedDawStillHoldsTheAppDown()
{
    Rig rig;
    if (! rig.matched()) return false;
    const auto at = rig.route->initialMatchDisplay (epoch);
    if (! rig.seconds (15, 0.f, 0.02f) || std::abs (rig.top() - 0.05f) > 0.002f) return false; // not turned up
    if (! rig.seconds (25, 0.f, 0.16f)) return false;
    const auto now = rig.route->initialMatchDisplay (epoch);
    if (rig.top() > 0.2f * 1.8f) { std::cerr << "stopped DAW, App at " << rig.top() << "\n"; return false; }
    return now.known && now.baseGainDb == at.baseGainDb && now.originalAppLufs == at.originalAppLufs
        && now.originalDawLufs == at.originalDawLufs && now.shortfallDb == at.shortfallDb;
}

// The App's level is on its way up at 6 dB/s. To the DAW and back does not skip the rest of that way.
inline bool backFromTheDawGoesOnFromTheSameLevel()
{
    Rig rig;
    if (! rig.matched() || ! rig.seconds (13, 0.2f, 0.16f) || ! rig.seconds (1, 0.2f, 0.16f)) return false;
    // A new match says 10 dB more. The worker is left out here: nothing but the way up is looked at.
    rig.route->publishMatch (app_compare::planMatch ({-17, -14, 100, 100, epoch}, {-29, -26, 100, 100, epoch}, epoch));
    const auto blocks = [&] (int count) { for (int i = 0; i < count; ++i) if (! rig.block (0.2f, 0.04f)) return false; return true; };
    if (! blocks (8)) return false;
    const float before = rig.top();
    rig.route->select (false);
    if (! blocks (8) || ! rig.dawExact()) return false;
    rig.route->select (true);
    if (! blocks (12)) return false;
    if (rig.top() > before * 1.09f) { std::cerr << "back at " << rig.top() << " after " << before << "\n"; return false; } // 0.7 dB
    return blocks (1500) && rig.top() > before * 2.5f;
}

// The match worker was held up while the first ten seconds were collected: it measures again.
inline bool aHeldUpWorkerMeasuresAgain()
{
    Rig rig;
    if (! rig.arm()) return false;
    rig.route->select (true);
    if (! rig.seconds (3, 0.2f, 0.08f) || rig.route->matchPercent() < 25) return false;
    for (int i = 0; i < 6000; ++i) if (! rig.block (0.2f, 0.08f)) return false;
    // What is shown goes back with the measurement: not the three seconds from before.
    if (! rig.run (1, 0.2f, 0.08f) || rig.result != Match::Result::pending || rig.route->matchPercent() > 1) return false;
    // Nor an App that has gone quiet meanwhile, shown as heard because it was before.
    Rig quiet;
    if (! quiet.arm()) return false;
    quiet.route->select (true);
    if (! quiet.seconds (3, 0.2f, 0.08f) || ! quiet.route->appSignal()) return false;
    for (int i = 0; i < 6000; ++i) if (! quiet.block (0.2f, i < 5000 ? 0.08f : 0.f)) return false;
    if (! quiet.run (1, 0.2f, 0.f) || quiet.route->appSignal() || (quiet.route->pairedSignals() & 2u) != 0) return false;
    return rig.seconds (11, 0.2f, 0.08f) && rig.result == Match::Result::matched
        && std::abs (rig.route->initialMatchDisplay (epoch).baseGainDb - 20 * std::log10 (2.5f)) < 0.1f;
}

// The DAW hands over more frames at once than the App can be written into: silence, and the App afterwards. An offline
// block of that size is the DAW's own.
inline bool aBlockTooLargeForTheAppIsSilent()
{
    constexpr int large = app_compare::RefBlockReader::maxFrames + 1;
    auto a = std::make_unique<std::array<float, large>>(), b = std::make_unique<std::array<float, large>>();
    float* wide[] {a->data(), b->data()};
    Rig rig;
    if (! rig.matched()) return false;
    a->fill (0.5f); b->fill (-0.5f);
    if (! rig.route->render (wide, 2, large, 48000, rig.tick, playing, [] {}) || ! rig.route->outputSilenced()
        || ! std::all_of (a->begin(), a->end(), [] (float x) { return x == 0.f; }) || *a != *b) return false;
    if (! rig.block (0.2f, -1) || ! rig.silent() || ! rig.run (80, 0.2f, 0.08f) || std::abs (rig.top() - 0.2f) > 0.004f) return false;
    // The caller cleared the block itself: what follows comes up from silence, not over the DAW.
    rig.route->noteHostBlockWithoutApp (true);
    if (! rig.route->outputSilenced() || ! rig.block (0.2f, -1) || ! rig.silent() || ! rig.run (80, 0.2f, 0.08f)) return false;
    // A bypass while the App is missing: the DAW is what plays, and what is shown.
    if (! rig.run (40, 0.2f, -1) || ! rig.route->outputSilenced()) return false;
    rig.route->noteHostBlockWithoutApp();
    if (rig.route->outputSilenced() || ! rig.run (80, 0.2f, 0.08f)) return false;
    auto offline = playing;
    offline.offline = true;
    a->fill (0.5f);
    return ! rig.route->render (wide, 2, large, 48000, rig.tick, offline, [] {}) && ! rig.route->outputSilenced()
        && std::all_of (a->begin(), a->end(), [] (float x) { return x == 0.5f; });
}

// The match went down while the DAW was heard. The App never comes back above it.
inline bool backFromTheDawStartsAtALowerMatch()
{
    Rig rig;
    if (! rig.matched()) return false;
    rig.route->select (false);
    const auto blocks = [&] (int count) { for (int i = 0; i < count; ++i) if (! rig.block (0.2f, 0.16f)) return false; return true; };
    if (! blocks (8) || ! rig.dawExact()) return false;
    rig.route->publishMatch (app_compare::planMatch ({-17, -14, 100, 100, epoch}, {-15, -12, 100, 100, epoch}, epoch));
    rig.route->select (true);
    for (int i = 0; i < 20; ++i)
        if (! blocks (1) || rig.top() > (i < 5 ? 0.21f : 0.13f)) { std::cerr << "back at " << rig.top() << " in block " << i << "\n"; return false; }
    return rig.top() > 0.12f;
}

// The DAW stops for less than a second again and again while the match is still on its way up. What was decided while it
// played may be reached (0.5 dB takes 83 ms); nothing more is added over a silent DAW.
inline bool theAppNeverGrowsOverASilentDaw()
{
    Rig rig;
    if (! rig.matched()) return false;
    const float start = rig.top();
    for (int turn = 0; turn < 24; ++turn)
    {
        if (! rig.seconds (0.97, 0.4f, 0.08f) || ! rig.seconds (0.2, 0.f, 0.08f)) return false;
        const float before = rig.top();
        if (! rig.seconds (0.7, 0.f, 0.08f)) return false;
        if (rig.top() > before * 1.01f) { std::cerr << "grew from " << before << " to " << rig.top() << "\n"; return false; }
    }
    return rig.top() > start * 1.2f; // and the DAW's own level was followed all the same
}

// The App plays on and sends silence: that is the App's silence, not a sign of the DAW.
inline bool aQuietAppIsNotTheDaw()
{
    Rig rig;
    if (! rig.matched() || rig.route->outputSilenced() || ! rig.run (40, 0.2f, 0.f)) return false;
    return rig.rendered && rig.silent() && rig.route->outputSilenced()
        && rig.run (40, 0.2f, 0.08f) && ! rig.route->outputSilenced();
}

// After a gap the App's first blocks only fill its delay line: still silence, still not the DAW.
inline bool comingBackIsNotTheDaw()
{
    Rig rig;
    if (! rig.matched()) return false;
    for (int turn = 0; turn < 3; ++turn)
    {
        for (int i = 0; i < 160; ++i) if (! rig.block (0.2f, -1)) return false;
        if (! rig.silent() || ! rig.route->outputSilenced()) return false;
        if (! rig.block (0.2f, 0.08f) || ! rig.rendered || ! rig.silent() || ! rig.route->outputSilenced()) return false;
    }
    return rig.run (80, 0.2f, 0.08f) && ! rig.route->outputSilenced();
}

// A block was lost while the worker still had older ones to read: none of those is measured with what comes after.
inline bool nothingIsJoinedAcrossALostBlock()
{
    auto queue = std::make_unique<app_compare::PostAppMatchQueue>();
    Rig rig;
    if (! rig.arm()) return false;
    std::array<float, size> l {}, r {};
    float* pcm[] {l.data(), r.data()};
    app_compare::RefBlockReader app;
    unsigned heard = 0;
    for (int i = 0; i < 1 << 16 && ! queue->overflow(); ++i) queue->copy (pcm, app, size, 2, 48000);
    if (! queue->overflow()) return false;
    queue->consume ([&] (const auto&) { if (++heard == 1) (void) queue->takeOverflow(); });
    if (heard != 1) return false;
    queue->copy (pcm, app, size, 2, 48000);
    queue->consume ([&] (const auto&) { ++heard; });
    return heard == 2 && ! queue->overflow();
}

// The same inside one block: the ten seconds end in the middle of it and the loss is seen there. The rest of the block
// is from before the gap; as loud as it is here, it would show in the next measurement.
inline bool theRestOfThatBlockIsOldToo()
{
    // 37.5 blocks to 100 ms: ten seconds end at a block's edge, and inside one where the DAW began 100 ms later.
    for (const int quiet : { 0, 38 })
    {
        Rig rig;
        if (! rig.arm()) return false;
        rig.route->select (true);
        if (! rig.run (quiet, 0.f, 0.08f) || ! rig.run (3450, 0.2f, 0.08f)) return false;
        const auto now = Match::Clock::time_point {} + std::chrono::microseconds (2667 * rig.turn);
        for (int i = 0; i < 6000; ++i) if (! rig.block (1.f, 0.08f)) return false;
        rig.result = rig.worker.service (*rig.route, now); // the loss is seen where the ten seconds are full
        if (! rig.run (1, 0.02f, 0.02f) || rig.result != Match::Result::pending || rig.route->matchPercent() > 1) return false;
        if (! rig.seconds (11, 0.02f, 0.02f) || rig.result != Match::Result::matched
            || ! rig.route->initialMatchDisplay (epoch).known) return false;
        if (std::abs (rig.route->initialMatchDisplay (epoch).baseGainDb) > 0.05f)
        { std::cerr << "matched " << rig.route->initialMatchDisplay (epoch).baseGainDb << " dB off\n"; return false; }
    }
    return true;
}

inline bool all()
{
    const auto check = [] (bool ok, const char* what) { if (! ok) std::cerr << "APP chosen: " << what << "\n"; return ok; };
    bool ok = check (afterBypassTheDawStaysAway(), "the DAW came back after a bypass");
    ok &= check (notHeardYetStaysOnTheDaw(), "silence before the App was heard");
    ok &= check (aBusyOutputIsSilent(), "the DAW slipped through a busy output");
    ok &= check (theFirstMatchForgetsAPausedApp(), "matched at a volume that is gone");
    ok &= check (aStoppedDawStillHoldsTheAppDown(), "a stopped DAW ended the follow");
    ok &= check (backFromTheDawGoesOnFromTheSameLevel(), "the level jumped on the way back");
    ok &= check (aHeldUpWorkerMeasuresAgain(), "a full queue ended the comparison");
    ok &= check (aBlockTooLargeForTheAppIsSilent(), "the DAW slipped through a large block");
    ok &= check (backFromTheDawStartsAtALowerMatch(), "the App came back above its match");
    ok &= check (theAppNeverGrowsOverASilentDaw(), "the App grew over a silent DAW");
    ok &= check (aQuietAppIsNotTheDaw(), "a quiet App was shown as the DAW");
    ok &= check (comingBackIsNotTheDaw(), "an App coming back was shown as the DAW");
    ok &= check (nothingIsJoinedAcrossALostBlock(), "a lost block was measured across");
    ok &= check (theRestOfThatBlockIsOldToo(), "the end of an old block began the next measurement");
    return ok;
}
}

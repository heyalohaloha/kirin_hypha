#pragma once
// Included by AppCompareRefOutputTest.cpp: while matching, the two input signs follow the inputs.
// The paired 100 ms result is dropped when no newer one arrives within 300 ms of processed samples,
// so neither side can stay frozen on the last pair when the other application stops.
#include "AppCompareRefFixture.h"
#include <cstdio>

namespace hypha::tests::app_ref
{
inline bool signalAges()
{
    using R = app_compare::RefOutput;
    constexpr int block = 480; // 10 ms at 48 kHz
    enum class App { plays, silent, gone }; // silent packets, or no packets at all
    struct Side { bool daw; App app; };
    struct Scene { const char* name; Side before, after; bool lastPairDawSilent; };
    const Scene scenes[] {
        { "APP stops, no packets", {true, App::plays}, {true, App::gone}, true },
        { "APP stops, silence   ", {true, App::plays}, {true, App::silent}, false },
        { "APP plays again      ", {true, App::gone}, {true, App::plays}, true },
        { "DAW stops            ", {true, App::plays}, {false, App::plays}, false },
        { "both stop, no packets", {true, App::plays}, {false, App::gone}, false },
        { "both stop, silence   ", {true, App::plays}, {false, App::silent}, false },
    };
    bool passed = true;
    for (const auto& scene : scenes)
    {
        auto route = std::make_unique<R>();
        std::uint64_t now = 100, sequence = 1, first = 0;
        if (! route->armQuiescent ({identity, 48000, 1, stereo, 100000000}, epoch)
            || ! state (*route, wire::State::audioValid, now)) return false; // no match published yet
        route->select (true);
        std::array<float, block> pcm {};
        const float* in[] {pcm.data(), pcm.data()};
        int dawMs = -1, appMs = -1;
        for (int step = 0; step < 150; ++step) // the change comes after 500 ms
        {
            const auto side = step < 50 ? scene.before : scene.after;
            pcm.fill (side.daw ? 0.5f : 0.0f);
            route->noteDAW (in, 2, block, true);
            route->discardQueuedAudio (now); // nothing renders while matching in this scene
            const std::uint32_t value = side.app == App::plays ? 0x3e800000u : 0u;
            if (side.app != App::gone)
            {
                if (! pushSized (*route, sequence++, first, ++now, 64, value, value)) return false;
                first += 64;
                // The worker pairs the two sides only while the application sends.
                if (step % 10 == 9)
                    route->noteMatchTick (side.daw && ! (scene.lastPairDawSilent && step == 49),
                                          side.app == App::plays, 1, 1);
            }
            else if (step == 0 && scene.lastPairDawSilent)
                route->noteMatchTick (false, false, 0, 0); // the pair left from before the stop
            if (step == 49 && scene.before.app != App::gone && ! route->pairedSignals()) return false; // the scene must be in the matching stage
            const bool daw = route->dawSignal(), app = route->appSignal();
            if (step < 50) continue;
            const int ms = (step - 50 + 1) * 10;
            if (daw != side.daw) dawMs = -1; else if (dawMs < 0) dawMs = ms;
            if (app != (side.app == App::plays)) appMs = -1; else if (appMs < 0) appMs = ms;
        }
        std::printf ("signal %s : DAW sign right from %d ms, APP sign right from %d ms\n", scene.name, dawMs, appMs);
        // -1: still wrong one second after the change.
        passed = passed && dawMs == 10 && appMs > 0 && appMs <= 310;
    }
    return passed;
}
}

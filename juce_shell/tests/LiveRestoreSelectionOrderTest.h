#pragma once
#include "FixtureEngineClock.h"
#include "../src/live_compare/LiveBlindSession.h"
#include <initializer_list>

namespace hypha::tests
{
using namespace live_compare;
struct LifecycleClock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setTimeInSamples (position);
        info.setTimeInSeconds (static_cast<double> (position) / 48000.0);
        engine.name (info);
        return info;
    }
    std::int64_t position = 0;
    bool playing = false;
    hypha::tests::FixtureEngineClock engine;
};

inline bool shouldRequestSecond (const BlindView& trial) noexcept
{
    return trial.played == 1 && trial.selected != 2;
}

template<class Require>
void verifyRestoreSelectionOrder (Require require)
{
    constexpr int frames = 8192; // the real lifecycle fixture's block size
    for (const bool repeatSelection : { true, false })
    {
        BlindSession trial;
        trial.start (true); // Source 1 is PRE, Source 2 is POST
        const auto audio = [&]
        {
            trial.observeAnswer (trial.command(), true, true, false, 1, 1, frames, frames, frames);
        };
        audio(); audio();
        require (trial.view().played == 1, "the first source has a real session receipt");
        for (int tick = 0; tick < 5; ++tick)
        {
            const auto shown = trial.view();
            if (shown.played == 1 && (repeatSelection || shouldRequestSecond (shown)))
                require (trial.select (2), "the timer can request the second source");
            audio(); // fixed order: one timer opportunity then one callback
        }
        require (trial.view().played == (repeatSelection ? 1 : 3),
                 "repeating the selection discards transition progress; a single request earns both receipts");
    }
}
}

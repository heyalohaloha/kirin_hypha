#pragma once
#include "SpaceLiveContract.h"
#include "../src/HyphaSpaceNoInput.h"

// 音が来ていない SPACE は「入力信号なし」を出し、音・値・別の案内がある時は出さない。
namespace hypha::tests
{
inline void verifySpaceNoInput (KirinMeterSession meter)
{
    using space_live_contract::require;
    using space_no_input::showing;
    space_live::LiveTap tap; tap.prepare (48'000);
    juce::Component owner; owner.setVisible (true);
    space_live::Display screen (owner, [] {}); screen.setSource (&tap); screen.setPresented (true);
    const auto silent = std::vector<float> (128, 0.0f), loud = space_live_contract::signal (64);
    constexpr std::uint64_t stamp = 1'000'000'000;

    meter.balance_state = KIRIN_BALANCE_UNAVAILABLE;
    meter.correlation = std::numeric_limits<double>::quiet_NaN();
    require (screen.dark() && showing (meter, true, &screen), "an empty trace without values says no input");
    tap.push (silent.data(), 64, 2, true, true, 0, stamp);
    require (screen.refresh (stamp) && screen.dark() && showing (meter, true, &screen),
             "digital silence says no input");
    require (! showing (meter, false, &screen), "before the first measurement the play hint owns the field");
    require (! showing (meter, true, nullptr), "without a live trace the field state owns the field");
    auto valued = meter; valued.balance_state = KIRIN_BALANCE_LEFT_ONLY;
    require (! showing (valued, true, &screen), "a balance value is input");
    valued = meter; valued.correlation = 0.0;
    require (! showing (valued, true, &screen), "a correlation value is input");
    valued = meter; valued.channels = 1;
    require (! showing (valued, true, &screen), "mono keeps its own notice");
    tap.push (loud.data(), 64, 2, true, true, 64, stamp + 1'000'000);
    require (screen.refresh (stamp + 1'000'000) && ! screen.dark() && ! showing (meter, true, &screen),
             "audible points are input");
}
}

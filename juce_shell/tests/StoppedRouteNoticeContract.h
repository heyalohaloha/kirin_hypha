#pragma once

#include "../src/signal/ProductBlockMessage.h"

// Cubase calls a track whose Monitor is off, but without a transport. The first step it names is the
// same as when no call arrives at all; every other DAW keeps the words of its own state.
inline bool stoppedRouteWordsHold()
{
    using hypha::signal_product::stoppedRouteNotice;
    using ReadState = hypha::signal_product::PassiveObservation::ReadState;
    const auto says = [] (ReadState why, const char* daw, const char* code)
    { return juce::String (stoppedRouteNotice (why, 2, daw)) == code; };
    constexpr auto* monitorFirst = "BLOCKED CUBASE NO RECENT PROCESSING";
    return says (ReadState::transport, "Cubase16", monitorFirst)
        && says (ReadState::noRecentCallback, "Cubase16", monitorFirst)
        && stoppedRouteNotice (ReadState::transport, 2, "Live") == nullptr
        && stoppedRouteNotice (ReadState::transport, 2, "Cakewalk Sonar") == nullptr
        && stoppedRouteNotice (ReadState::renderClock, 2, "Cubase16") == nullptr;
}

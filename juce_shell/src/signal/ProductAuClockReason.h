#pragma once
// The AUTO reason code for a Logic/AU stopped-clock check that is not ready yet. The code is
// internal; MeasureLayout.h turns it into the sentence the screen shows.
#include "PassiveObservation.h"

namespace hypha::signal_product::reason
{
// A currently missing transport/callback is different from a host capability.
constexpr bool vst3StoppedTransportNotice (PassiveObservation::ReadState state) noexcept
{
    using State = PassiveObservation::ReadState;
    return state == State::noRecentCallback || state == State::transport;
}
inline const char* blockedAuClock (PassiveObservation::ReadState state) noexcept
{
    using State = PassiveObservation::ReadState;
    switch (state)
    {
        case State::noRecentCallback: return "BLOCKED AU NO CALLBACK";
        case State::playing: return "BLOCKED PLAYING";
        case State::transport: return "BLOCKED AU TRANSPORT";
        case State::projectPosition: return "BLOCKED AU POSITION";
        case State::renderClock: return "BLOCKED AU RENDER CLOCK";
        case State::format: return "BLOCKED AU FORMAT";
        case State::variableVstQuantum: return "BLOCKED VST CALLBACK SIZE CHANGING";
        case State::formatTransition: return "BLOCKED NATIVE FORMAT CHANGED";
        case State::offlineRender: return "BLOCKED OFFLINE RENDER";
        case State::recordingOrBypass: return "BLOCKED AU RECORDING OR BYPASS";
        case State::output: return "BLOCKED OUTPUT";
        default: return "BLOCKED AU CLOCK PENDING";
    }
}
}

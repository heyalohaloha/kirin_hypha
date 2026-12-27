#pragma once
#include <cmath>
#include <cstddef>

namespace hypha::live_compare
{
enum class SignalHint { unknown, bothSilent, preSilent, postSilent, nonzero };

// The producer calls this only on aligned, copied ordinary stereo windows
// after both established MATCH policies have refused. No threshold is changed.
inline SignalHint finiteSignalHint (const float* pre, const float* post, std::size_t samples) noexcept
{
    if (! pre || ! post || ! samples) return SignalHint::unknown;
    bool preAudio = false, postAudio = false;
    for (std::size_t i = 0; i < samples; ++i)
    {
        if (! std::isfinite (pre[i]) || ! std::isfinite (post[i])) return SignalHint::unknown;
        preAudio |= pre[i] != 0.f;
        postAudio |= post[i] != 0.f;
    }
    if (!preAudio) return postAudio ? SignalHint::preSilent : SignalHint::bothSilent;
    return postAudio ? SignalHint::nonzero : SignalHint::postSilent;
}

constexpr const char* namedSignalNotice (SignalHint hint) noexcept
{
    switch (hint)
    {
        case SignalHint::bothSilent: return "No sound reached PRE or POST.\nCheck mute, solo and monitoring.";
        case SignalHint::preSilent:  return "No sound reached PRE.\nCheck mute, solo and monitoring.";
        case SignalHint::postSilent: return "No sound reached POST.\nCheck mute, solo and monitoring.";
        case SignalHint::nonzero: return "No MATCH: insufficient signal.\nTry a louder or longer passage.";
        case SignalHint::unknown: break;
    }
    return "Signal too weak. Check input levels";
}
}

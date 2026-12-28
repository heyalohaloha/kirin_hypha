#pragma once
#include <cstdint>
namespace hypha::app_compare {
// Control worker before capture; not on the audio callback. Explicit elapsed
// budget tolerates a coarse clock; a successful real fence is still mandatory.
template<class Now,class Cancel,class Ready,class Wait>
bool waitForWinAppReader (Now now, Cancel cancel, Ready ready, Wait wait)
{
    const auto begin = now();
    while (!cancel() && static_cast<std::uint64_t>(now() - begin) < 1500u) {
        if (ready()) return true;
        wait();
    }
    return false;
}
}

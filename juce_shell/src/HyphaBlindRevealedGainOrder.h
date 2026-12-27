#pragma once
#include <utility>
namespace hypha::blind_preference
{
// A gain row cannot expose the current trial's assignment earlier than its buttons.
constexpr bool showRevealedGains (bool singleListen, bool currentRoundAnswered) noexcept
{
    return singleListen || currentRoundAnswered;
}
constexpr std::pair<double, double> inRevealedButtonOrder (bool firstPre, double pre, double post) noexcept
{
    return firstPre ? std::pair<double, double> { pre, post } : std::pair<double, double> { post, pre };
}
}

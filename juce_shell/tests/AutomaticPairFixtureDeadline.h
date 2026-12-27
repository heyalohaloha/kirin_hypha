#pragma once
#include <chrono>
namespace hypha::test_pair_deadline
{
// This is a fixture deadline, not a longer product eligibility or scan budget.
// While recording, automatic pairing is deliberately ineligible.
inline bool expired(bool released,std::chrono::steady_clock::time_point now,
                    std::chrono::steady_clock::time_point opened,
                    std::chrono::steady_clock::time_point releasedAt) noexcept {
    return now - (released ? releasedAt : opened) > std::chrono::seconds(5);
}
}

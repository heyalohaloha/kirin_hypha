#pragma once
#include <cmath>
#include <optional>

namespace hypha::time_history
{
// A historical last-known value may be used within one playback run only.
template <typename Rows, typename ReadValue>
std::optional<double> latestValueInRun (const Rows& rows, ReadValue value)
{
    if (rows.empty()) return {};
    const auto& end = rows.back();
    for (auto it = rows.rbegin(); it != rows.rend(); ++it)
    {
        if (it->generation != end.generation || it->run_id != end.run_id) break;
        const auto v = value (*it);
        if (std::isfinite (v)) return v;
    }
    return {};
}
}

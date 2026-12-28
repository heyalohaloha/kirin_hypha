#pragma once

namespace hypha::space_guard
{
constexpr bool showLiveTrace (unsigned channels, bool haveFormat) noexcept
{
    // A stopped/inactive meter can still know the input layout. A missing current reading
    // does not turn a known mono layout back into unknown.
    return ! haveFormat || channels == 0 || channels == 2;
}
constexpr bool showStereoMetrics (unsigned channels, bool hasMeter) noexcept
{
    return hasMeter && channels == 2;
}
}

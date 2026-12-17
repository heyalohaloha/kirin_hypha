#pragma once

namespace hypha::live_compare
{
enum class AutomaticPairTrack { unknown, same, different, moving };

constexpr AutomaticPairTrack automaticPairTrack (int own, int other, bool still, bool complete) noexcept
{
    if (! still) return AutomaticPairTrack::moving;
    if (! complete) return AutomaticPairTrack::unknown;
    if (own == 1 && other == 0) return AutomaticPairTrack::same;
    if (own == 0 && other == 1) return AutomaticPairTrack::different;
    return AutomaticPairTrack::unknown;
}

constexpr bool deferAutomaticPair (AutomaticPairTrack evidence) noexcept
{
    return evidence == AutomaticPairTrack::different || evidence == AutomaticPairTrack::moving;
}
}

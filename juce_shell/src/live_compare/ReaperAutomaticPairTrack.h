#pragma once
#include <set>

namespace hypha::live_compare
{
enum class AutomaticPairTrack { unknown, same, different, moving, absentFromCompleteProject };

constexpr AutomaticPairTrack automaticPairTrack (int own, int other, bool still, bool complete) noexcept
{
    if (! still) return AutomaticPairTrack::moving;
    if (! complete) return AutomaticPairTrack::unknown;
    if (own == 1 && other == 0) return AutomaticPairTrack::same;
    if (own == 0 && other == 1) return AutomaticPairTrack::different;
    if (own == 0 && other == 0) return AutomaticPairTrack::absentFromCompleteProject;
    return AutomaticPairTrack::unknown;
}

constexpr bool deferAutomaticPair (AutomaticPairTrack evidence) noexcept
{
    return evidence == AutomaticPairTrack::different || evidence == AutomaticPairTrack::moving
        || evidence == AutomaticPairTrack::absentFromCompleteProject;
}
// Message-thread scans can alternate between several unclaimed PREs. Only a
// positive same-track observation releases that particular PRE for auto-pair.
template <class Id>
class AutomaticPairTrackHistory
{
public:
    bool defer (const Id& id, AutomaticPairTrack track)
    {
        if (track == AutomaticPairTrack::different || track == AutomaticPairTrack::absentFromCompleteProject) remote.insert (id);
        if (track == AutomaticPairTrack::same) remote.erase (id);
        return deferAutomaticPair (track)
            || (track == AutomaticPairTrack::unknown && remote.find (id) != remote.end());
    }
private:
    std::set<Id> remote;
};
}

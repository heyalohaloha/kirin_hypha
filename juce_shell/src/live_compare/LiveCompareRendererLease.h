#pragma once
#include <tuple>

namespace hypha::live_compare
{
// A test re-prepares the host format here: after LISTEN read its start conditions, before the ring opens.
inline void (*beforeRendererLeaseForTest)() = nullptr;
// After the selected ring opened, before LISTEN revalidates and publishes it.
inline void (*beforeListenPublicationForTest)() = nullptr;

// A new prepare/authority with the same rate and channel count is still a generic refusal.
template <typename Format>
bool changedListenHostLayout (const Format& before, const Format& now)
{
    return std::get<0> (before) != std::get<0> (now) || std::get<1> (before) != std::get<1> (now);
}

// Message thread only. The renderer shares the ring's RT lease: no buffer may be resized
// while a callback can still enter through the old publication.
template <typename Slot, typename Collect, typename Prepare>
bool prepareRendererAfterLease (Slot& slot, bool fadePending, Collect&& collect, Prepare&& prepare)
{
    if (beforeRendererLeaseForTest) beforeRendererLeaseForTest();
    if (fadePending) return false;
    slot.retire();
    if (! collect (slot)) return false;
    prepare();
    return true;
}
}

#pragma once
#include "RtPublicationSlot.h"
#include <mutex>

namespace hypha::local_blind
{
// Realtime never touches the writer mutex. Non-RT reads are counted and never inspect
// the unique_ptr owner. Only publication bookkeeping/ownership is serialized here;
// the mutex is not held across callbacks, mapping creation, or a retry/wait loop.
template <typename Payload>
class CountedPublicationSlot final
{
public:
    auto borrowControl() const noexcept { return slot.borrowControl(); }
    template <typename Op>
    bool withControlReader (Op&& operation) const
    { return slot.withControlReader (std::forward<Op> (operation)); }
    template <typename Op>
    bool withRealtime (Op&& operation) noexcept
    { return slot.withRealtime (std::forward<Op> (operation)); }
    bool hasPublishedRealtime() const noexcept { return slot.hasPublishedRealtime(); }

    bool publish (std::unique_ptr<Payload> payload) noexcept
    { const std::lock_guard<std::mutex> guard (write); return slot.publish (std::move (payload)); }
    bool retire (bool collectNow = true) noexcept
    { const std::lock_guard<std::mutex> guard (write); return slot.retire (collectNow); }
    bool collect() noexcept
    { const std::lock_guard<std::mutex> guard (write); return slot.collect(); }
    bool hasStorage() const noexcept
    { const std::lock_guard<std::mutex> guard (write); return slot.hasStorage(); }

private:
    mutable std::mutex write;
    mutable RtPublicationSlot<Payload> slot;
};
}

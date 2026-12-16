#pragma once
#include "ProductSignalApi.h"
#include <utility>

namespace hypha::signal_product::admission_diag
{
// The message-thread controller owns the scope. The registry factory is only
// observed synchronously in the POST image; no diagnostic ABI crosses PRE/POST.
struct Scope
{
    Scope*& slot;
    Scope* previous;
    const char* first {};
    const EndpointIdentity* peer() const noexcept { return hasPre ? &pre : nullptr; }
    EndpointIdentity pre {};
    bool hasPre {};
    Scope() noexcept : slot (current()), previous (std::exchange (slot, this)) {}
    ~Scope() { slot = previous; }
    static Scope*& current() noexcept { static thread_local Scope* value {}; return value; }
};
inline bool reject (const char* reason) noexcept
{
    if (auto* s = Scope::current(); s && ! s->first) s->first = reason;
    return false;
}
inline void observedPre (const EndpointIdentity& id) noexcept
{
    if (auto* s = Scope::current()) { s->pre = id; s->hasPre = true; }
}
}

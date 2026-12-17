#pragma once
#include "ProductSignalApi.h"
#include <optional>
#include <utility>

namespace hypha::signal_product { class ProductEndpoint; }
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
// The controller creates this scope on the message thread only. Its methods
// run after Endpoint::service returns, outside the registry's mutex.
class Observation
{
    const juce::File* log {};
    std::optional<Scope> scope;
public:
    explicit Observation (bool messageThread);
    bool enabled() const noexcept { return scope.has_value() && log && *log != juce::File {}; }
    const char* firstRejection() const noexcept { return scope ? scope->first : nullptr; }
    void auHost (Word report, bool isPost, std::uint32_t pid, Word& seen);
    void pre (ProductEndpoint&, const EndpointIdentity&, const RunSpec&);
    void post (ProductEndpoint&, const EndpointIdentity&, const RunSpec&,
               const Status&, bool statusKnown, bool valid, bool present,
               const char* reason, Word mode, Word revision, bool noOutput);
};
}

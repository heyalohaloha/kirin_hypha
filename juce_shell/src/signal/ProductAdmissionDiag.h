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
    const char* localMacStoppedFamily {};
    bool localMacStoppedHal {};
    const EndpointIdentity* peer() const noexcept { return hasPre ? &pre : nullptr; }
    EndpointIdentity pre {};
    bool hasPre {};
    bool localStoppedVst3Geometry {};
    const char* stoppedContentPlan {};
    Word clockRun {}, clockTake {}, workerObservation {}, crossedBlocks {};
    unsigned preClock {}, postClock {};
    Scope() noexcept : slot (current()), previous (std::exchange (slot, this)) {}
    ~Scope() { slot = previous; }
    static Scope*& current() noexcept { static thread_local Scope* value {}; return value; }
};
inline bool reject (const char* reason) noexcept
{
    if (auto* s = Scope::current(); s && ! s->first) s->first = reason;
    return false;
}
inline void observeLocalStoppedVst3Geometry() noexcept
{
    if (auto* s = Scope::current()) s->localStoppedVst3Geometry = true;
}
inline void observeStoppedContentPlan (const char* stage) noexcept
{
    if (auto* s = Scope::current()) s->stoppedContentPlan = stage;
}
inline void observeStoppedClock (Word run, Word take, unsigned preSource, unsigned postSource, Word relativeWorkers,
                                 Word crossedBlocks = 0) noexcept
{
    if (auto* s = Scope::current())
    {
        s->clockRun = run; s->clockTake = take;
        s->preClock = preSource; s->postClock = postSource;
        s->workerObservation = relativeWorkers;
        s->crossedBlocks = crossedBlocks;
    }
}
inline void observedPre (const EndpointIdentity& id) noexcept
{
    if (auto* s = Scope::current()) { s->pre = id; s->hasPre = true; }
}
inline void observeLocalMacStoppedDevice (const char* family, bool halSeen) noexcept
{
    if (auto* s = Scope::current()) { s->localMacStoppedFamily = family; s->localMacStoppedHal = halSeen; }
}
// The controller creates this scope on the message thread only. Its methods
// run after Endpoint::service returns, outside the registry's mutex.
enum class LogicAttempt { noGeneration, busy, staleGeneration, modeMismatch, planMismatch, nativeRejected, nativeAccepted };
constexpr const char* logicAttemptLabel (LogicAttempt step) noexcept
{
    switch (step)
    {
        case LogicAttempt::noGeneration: return "no_control_generation";
        case LogicAttempt::busy: return "request_pending";
        case LogicAttempt::staleGeneration: return "stale_control_generation";
        case LogicAttempt::modeMismatch: return "mode_changed";
        case LogicAttempt::planMismatch: return "plan_changed";
        case LogicAttempt::nativeRejected: return "native_control_rejected";
        case LogicAttempt::nativeAccepted: return "native_control_accepted";
    }
    return "unobserved";
}
void appendLogicStartRequest (bool automatic, Word generation, std::uint32_t pid, LogicAttempt step);
constexpr bool belongsToAutoPress (Word press, Word expected, Word observed, bool known) noexcept
{
    return press != 0 && expected != 0 && known && expected == observed;
}
constexpr unsigned logicAutoStatusMask (Word press, Word expected, const Status& state, bool known,
                                        bool hadTail, bool outputFence) noexcept
{
    if (! belongsToAutoPress (press, expected, state.generation, known)) return 0;
    return (state.started ? 1u : 0u) | (state.witnessTrip == WitnessObservation::quiet ? 2u : 0u)
         | (state.owns ? 4u : 0u) | (state.tail ? 8u : 0u) | (state.revoked ? 16u : 0u)
         | (hadTail && ! state.tail && ! state.owns && ! outputFence ? 32u : 0u);
}
// Drains ProductWaitCause.h into the same opt-in log (message thread).
void appendWaitCauses();
Word beginLogicAutoPress (Word generation, std::uint32_t pid);
bool appendLogicAutoPress (Word press, Word generation, std::uint32_t pid, const char* observation);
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

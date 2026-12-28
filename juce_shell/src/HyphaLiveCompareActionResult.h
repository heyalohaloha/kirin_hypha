#pragma once

#include "live_compare/LiveCompareMatch.h"
#include "live_compare/LiveCompareRecovery.h"
#include <cmath>
#include "HyphaDisplayDecimal.h"
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace hypha::live_compare_ui
{
enum class ActionFaultScope { duringAction, includingOpeningRefresh };
enum class ActionOutcome { success, refusal, stale };
enum class ActionCompletion { published, newFault, stale, ineligible };
enum class AutoReadiness { ready, stale, timing, match, limited, blocked };

constexpr bool sameListenMenu (std::uint64_t openedListen, std::uint64_t currentListen,
                               std::uint64_t openedPair, std::uint64_t currentPair) noexcept
{
    return openedListen == currentListen && openedPair == currentPair;
}

// INV-LC16: how far AUTO stays from the match at a limit. Within the tolerance it is not worth a line.
inline std::string autoLimitNotice (live_compare::FollowLimit limit, double shortDb, bool candidate = false)
{
    if (! std::isfinite (shortDb) || limit == live_compare::FollowLimit::none || std::fabs (shortDb) <= live_compare::followToleranceDb) return {};
    std::ostringstream formatted; formatted.imbue (std::locale::classic());
    formatted << std::fixed << std::setprecision (1) << hypha::display_decimal::rounded (std::fabs (shortDb), 1);
    const auto amount = formatted.str();
    const auto* role = candidate ? "A " : "PRE ";
    if (limit == live_compare::FollowLimit::ceiling) return std::string ("AUTO at TP ceiling: ") + role + amount + " dB quieter";
    const auto* where = limit == live_compare::FollowLimit::range ? "AUTO at 24 dB: " : "AUTO 6 dB from MATCH: ";
    return std::string (where) + role + amount + (shortDb > 0.0 ? " dB quieter" : " dB louder");
}

// Message-thread action boundary, with no retained state. An opening refresh acknowledges old
// history before the action; only faults after that point supersede a successful result. AUTO
// additionally must not re-enable itself after an opening refresh just stopped it.
template <typename Action, typename Synchronize, typename Current, typename Publish>
ActionCompletion performAction (ActionFaultScope scope, Action action, Synchronize synchronize,
                                Current current, Publish publish)
{
    const bool openingFault = synchronize();
    const auto outcome = action();
    const bool closingFault = synchronize();
    if (outcome == ActionOutcome::stale) return ActionCompletion::stale;
    if (outcome == ActionOutcome::success)
    {
        if (closingFault || (scope == ActionFaultScope::includingOpeningRefresh && openingFault))
            return ActionCompletion::newFault; // never replace a newly published fault with readiness text
        if (! current()) return ActionCompletion::ineligible;
    }
    publish(); // a direct refusal remains the latest result, not old retained history
    return ActionCompletion::published;
}

template <typename Status>
bool currentNamedAction (const Status& state, std::uint64_t generation, bool matched) noexcept
{
    return state.active && ! state.finishing && state.sessionGeneration == generation
        && (! matched || state.matched); // retained reason alone never vetoes a legal reMATCH
}

template <typename Status>
AutoReadiness autoReadiness (const Status& state, std::uint64_t generation) noexcept
{
    if (! currentNamedAction (state, generation, false)) return AutoReadiness::stale;
    // A content timing notice (INV-LC10) leaves PRE sounding: AUTO keeps following through it.
    if (state.interrupted || state.compensationOff) return AutoReadiness::blocked;
    if (state.matchLimited) return AutoReadiness::limited;
    using Reason = live_compare::RecoveryReason;
    switch (state.observation)
    {
        case Reason::none: case Reason::stopped: case Reason::positionChanged: case Reason::callbackGap:
        case Reason::projectClockMissing: case Reason::clockMissing: case Reason::calibrating: case Reason::contentAmbiguous:
        case Reason::writing: case Reason::beforeRun: case Reason::notWritten: case Reason::overwritten:
        case Reason::torn: case Reason::loopUnproven: case Reason::loopWaiting: case Reason::loopTooShort:
        case Reason::loopClockUnavailable: case Reason::cycleUnverified: case Reason::reaperFirstCycle:
        case Reason::reaperDelayUnverified: case Reason::reaperLoopTooShort: break;
        default: return AutoReadiness::blocked;
    }
    if (state.matched || state.matchHeld) return AutoReadiness::ready;
    if (state.verdict != live_compare::Verdict::accepted
        || state.observation != live_compare::RecoveryReason::none) return AutoReadiness::timing;
    if (! state.matched || ! state.matchReady) return AutoReadiness::match;
    return AutoReadiness::ready;
}
template <typename Status>
bool currentAutoAction (const Status& state, std::uint64_t generation) noexcept
{ return autoReadiness (state, generation) == AutoReadiness::ready; }

inline const char* autoReadinessNotice (AutoReadiness readiness) noexcept
{
    switch (readiness)
    {
        case AutoReadiness::timing: return "PRE timing pending. Retry AUTO shortly";
        case AutoReadiness::match: return "MATCH pending. Retry AUTO after MATCH";
        case AutoReadiness::limited: return "AUTO is off after a MATCH that reached the TP limit";
        case AutoReadiness::ready: case AutoReadiness::stale: case AutoReadiness::blocked: return "";
    }
    return "";
}
}

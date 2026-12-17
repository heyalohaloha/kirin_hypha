#include "../src/reference_audition/ReferenceStartIntent.h"
#include <array>
#include <cstdio>
#include <utility>

using Start = hypha::reference_audition::ReferenceStartIntent;
using Reason = Start::Reason;
using Phase = Start::Phase;
using Result = Start::Result;

namespace
{
constexpr Start::Identity picked {2, 3, 4, 5, 6};
const Start::Readiness ready {picked, true, true, true, true, true, true, true};

bool waitingReasons()
{
    using Field = bool Start::Readiness::*;
    const std::array<std::pair<Field, Reason>, 6> rows {{
        { &Start::Readiness::fresh, Reason::noHeartbeat },
        { &Start::Readiness::playing, Reason::stopped },
        { &Start::Readiness::positionKnown, Reason::positionUnknown },
        { &Start::Readiness::inside, Reason::outside },
        { &Start::Readiness::buffered, Reason::preparing },
        { &Start::Readiness::canStart, Reason::preparing }
    }};
    Start model;
    if (model.arm (picked, false) || model.arm ({}, true)) return false;
    const auto id = model.arm (picked, true);
    for (const auto& row : rows)
    {
        auto blocked = ready;
        blocked.*(row.first) = false;
        if (model.prepare (blocked) || model.view().id != id || !model.isWaiting()
            || model.view().reason != row.second || model.view().trial.valid() || model.view().trial.outputGateToken) return false;
    }
    return model.prepare (ready) == id && model.view().phase == Phase::committing
        && !model.prepare (ready) && model.complete (id, Result::started, {71, 11, 12}, picked)
        && model.matchesTrial (id, {71, 11, 12}) && !model.matchesTrial (id, {71, 11, 13})
        && !model.matchesTrial (id, {71, 10, 12}) && !model.matchesTrial (id + 1, {71, 11, 12})
        && !model.prepare (ready);
}

bool invalidation()
{
    using Field = Start::Id Start::Identity::*;
    const std::array<Field, 5> fields {{ &Start::Identity::editor, &Start::Identity::sourceSelection,
                                       &Start::Identity::restore, &Start::Identity::safety, &Start::Identity::offline }};
    for (const auto field : fields)
    {
        for (const bool alreadyCommitting : {false, true})
        {
            Start model;
            const auto old = model.arm (picked, true);
            auto changed = ready;
            ++(changed.identity.*field);
            if (alreadyCommitting)
            {
                if (model.prepare (ready) != old
                    || model.complete (old, Result::started, {72, 11, 12}, changed.identity)) return false;
            }
            else if (model.prepare (changed)) return false;
            if (model.view().phase != Phase::none) return false;
            const auto next = model.arm (changed.identity, true);
            if (next <= old || model.end (old)
                || model.complete (old, Result::started, {73, 11, 12}, changed.identity)
                || model.prepare (changed) != next) return false;
        }
    }
    Start hidden;
    hidden.arm (picked, true);
    auto notVisible = ready;
    notVisible.editorCurrent = false;
    return !hidden.prepare (notVisible) && hidden.view().phase == Phase::none;
}

bool singlePendingOwner()
{
    for (const int slot : {1, 2, 3})
    {
        Start model;
        auto normalOwner = picked; normalOwner.editor = 0;
        const auto normal = model.reserveAudition (slot, normalOwner, true);
        auto wrongSource = picked; ++wrongSource.sourceSelection;
        if (!normal || model.arm (picked, true) || model.reserveAudition (1 + slot % 3, picked, true)
            || model.inheritVersionWait (normal + 1, picked, true)
            || model.inheritVersionWait (normal, picked, false)
            || model.inheritVersionWait (normal, wrongSource, true)
            || model.view().id != normal || model.view().kind != Start::Kind::audition) return false;
        const auto blind = model.inheritVersionWait (normal, picked, true);
        if (slot != 1)
        {
            auto headless = ready; headless.editorCurrent = false; headless.identity = normalOwner;
            if (blind || model.view().id != normal || model.prepare (headless) != normal
                || !model.complete (normal, Result::started, {}, normalOwner)) return false;
            continue;
        }
        if (blind <= normal || model.view().kind != Start::Kind::versionBlind
            || model.end (normal) || model.reserveAudition (1, picked, true)
            || model.prepare (ready) != blind || !model.complete (blind, Result::started, {80, 11, 12}, picked)) return false;
    }
    return true;
}

bool retiredTrialCannotClearNewRequest()
{
    Start model;
    const auto first = model.arm (picked, true);
    if (!first || model.prepare (ready) != first
        || !model.complete (first, Result::started, {90, 13, 15}, picked)
        || model.retireTrial (first, {90, 13, 14})
        || !model.retireTrial (first, {90, 13, 15})) return false;

    const auto second = model.arm (picked, true);
    if (second <= first || model.retireTrial (first, {90, 13, 15})
        || model.retireTrial (second, {90, 13, 15}) || model.prepare (ready) != second
        || !model.complete (second, Result::started, {91, 14, 16}, picked)) return false;
    return !model.retireTrial (first, {90, 13, 15})
        && !model.retireTrial (second, {91, 13, 16})
        && model.matchesTrial (second, {91, 14, 16});
}

bool retryAndEnd()
{
    for (const bool endBeforeRetry : {false, true})
    {
        Start model;
        auto id = model.arm (picked, true);
        if (!id || model.arm (picked, true) != id || model.prepare (ready) != id
            || model.complete (id, Result::retryPages, {}, picked)
            || model.view().id != id || model.view().reason != Reason::transient) return false;
        if (endBeforeRetry)
        {
            if (!model.end (id) || model.end (id)) return false;
            const auto next = model.arm (picked, true);
            if (next <= id || model.end (id) || model.complete (id, Result::started, {74, 11, 12}, picked)) return false;
            id = next;
        }
        if (model.prepare (ready) != id || !model.complete (id, Result::started, {75, 11, 12}, picked)
            || model.complete (id, Result::started, {76, 11, 12}, picked)
            || !model.end (id) || model.view().phase != Phase::none) return false;
    }
    for (const auto refusal : {Result::refused, Result::started})
    {
        Start model;
        const auto id = model.arm (picked, true);
        if (model.prepare (ready) != id || model.complete (id, refusal, {}, picked)
            || model.view().phase != Phase::none) return false;
    }
    Start unowned;
    const auto id = unowned.arm (picked, true);
    return unowned.prepare (ready) == id && !unowned.complete (id, Result::started, {90, 11, 0}, picked)
        && unowned.view().phase == Phase::none;
}
}

namespace
{
bool carriesOnlyNormalSafetyRenewal()
{
    Start model;
    const auto id = model.reserveAudition (1, picked, true);
    auto permitted = ready;
    ++permitted.identity.safety;
    auto wrong = permitted.identity;
    ++wrong.offline;
    if (model.renewAuditionSafety (id, wrong) || model.renewAuditionSafety (id + 1, permitted.identity)) return false;
    wrong = permitted.identity; ++wrong.sourceSelection;
    if (model.renewAuditionSafety (id, wrong) || !model.renewAuditionSafety (id, permitted.identity)
        || model.view().id != id || model.prepare (permitted) != id) return false;
    model.end (id);
    const auto blind = model.arm (picked, true);
    return !model.renewAuditionSafety (blind, permitted.identity)
        && !model.prepare (permitted) && model.view().id == 0;
}

bool timedRetriesAndVerifiedReaderRenewal()
{
    Start model;
    const auto id = model.arm (picked, true);
    for (const auto& entry : { std::pair{Result::waitStopped, Reason::stopped},
                               std::pair{Result::waitPosition, Reason::positionUnknown},
                               std::pair{Result::waitOutside, Reason::outside} })
        if (model.prepare (ready) != id || model.complete (id, entry.first, {}, picked)
            || model.view().id != id || model.view().reason != entry.second || model.view().trial.valid())
            return false;
    using hypha::reference_audition::ReferenceSessionIdentity;
    const ReferenceSessionIdentity before { 6, 4, 13 }, renewed { 6, 7, 13 };
    return model.prepare (ready) == id && model.complete (id, Result::started, before, picked)
        && !model.refreshTrial (id, { 7, 7, 13 }) && !model.refreshTrial (id, { 6, 7, 21 })
        && !model.refreshTrial (id + 1, renewed) && model.refreshTrial (id, renewed)
        && !model.refreshTrial (id, before) && !model.retireTrial (id, before)
        && model.retireTrial (id, renewed) && model.view().id == 0;
}
}

int runReferenceStartIntentTable()
{
    if (!waitingReasons()) { std::fputs ("StartIntent: waiting readiness and one commit\n", stderr); return 1; }
    if (!invalidation()) { std::fputs ("StartIntent: stale identity, stale END, or hidden owner\n", stderr); return 1; }
    if (!singlePendingOwner()) { std::fputs ("StartIntent: V transfer and C/B exclusion\n", stderr); return 1; }
    if (!retiredTrialCannotClearNewRequest()) { std::fputs ("StartIntent: stale trial retirement\n", stderr); return 1; }
    if (!retryAndEnd()) { std::fputs ("StartIntent: reader retry, repeated END, or refused start\n", stderr); return 1; }
    if (!carriesOnlyNormalSafetyRenewal()) { std::fputs ("StartIntent: only exact normal wait renews safety\n", stderr); return 1; }
    if (!timedRetriesAndVerifiedReaderRenewal()) { std::fputs ("StartIntent: transport retry or verified reader renewal\n", stderr); return 1; }
    return 0;
}

#if defined(KIRIN_REFERENCE_START_INTENT_STANDALONE)
int main() { return runReferenceStartIntentTable(); }
#endif

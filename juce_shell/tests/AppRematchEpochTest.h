#pragma once

namespace hypha::tests::app_ref
{
inline bool replacementMatchCannotUseRetiredFacts()
{
    using namespace hypha::app_compare;
    const auto retired = planMatch ({-14.0, -6.0, 100, 100, epoch}, {-18.0, -4.1, 100, 100, epoch}, epoch);
    if (retired.status != MatchStatus::insufficientHeadroom
        || std::abs (retired.targetDb - 3.1) > 1e-7 || std::abs (retired.shortfallDb() - .9) > 1e-7)
        return false;
    // Choosing another generation cannot reuse the previous candidate or its UI shortfall.
    MatchSlew gain;
    auto next = epoch + 1;
    if (gain.prepare (retired, next) || admissiblePlan (retired, next)) return false;
    const auto mixed = planMatch ({-14., -6., 100, 100, next}, retired.source, next);
    if (mixed.status != MatchStatus::waiting || gain.prepare (mixed, next)) return false;
    const auto fresh = planMatch ({-16., -6., 100, 100, next}, {-18., -4.1, 100, 100, next}, next);
    return fresh.status == MatchStatus::ready && fresh.shortfallDb() == 0.0 && gain.prepare (fresh, next);
}
}

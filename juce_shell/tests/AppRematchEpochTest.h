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
// Equal track duration, loudness, or peaks are not source identity. An app
// reopened on the same cue and a later volume change need new matched facts.
inline bool twoSuccessiveReplacementsDoNotReuseTheSameSong()
{
    using namespace hypha::app_compare;
    const MatchFacts firstA {-17., -7., 100, 100, epoch};
    const MatchFacts firstApp {-21., -10., 100, 100, epoch};
    const auto original = planMatch (firstA, firstApp, epoch);
    if (original.status != MatchStatus::ready) return false;
    auto nextA = firstA, sameAudioOtherApp = firstApp;
    nextA.epoch = sameAudioOtherApp.epoch = epoch + 1;
    MatchSlew gain;
    if (admissiblePlan (original, epoch + 1) || gain.prepare (original, epoch + 1)
        || planMatch (nextA, firstApp, epoch + 1).status != MatchStatus::waiting) return false;
    const auto other = planMatch (nextA, sameAudioOtherApp, epoch + 1);
    if (other.status != MatchStatus::ready || ! gain.prepare (other, epoch + 1)) return false;

    auto thirdA = nextA, afterVolumeChange = sameAudioOtherApp;
    thirdA.epoch = afterVolumeChange.epoch = epoch + 2;
    afterVolumeChange.lufs = -17.;
    afterVolumeChange.peakDbtp = -8.;
    const auto third = planMatch (thirdA, afterVolumeChange, epoch + 2);
    return ! admissiblePlan (other, epoch + 2)
        && planMatch (thirdA, sameAudioOtherApp, epoch + 2).status == MatchStatus::waiting
        && third.status == MatchStatus::ready
        && std::abs (third.targetDb) < 1e-7
        && gain.prepare (third, epoch + 2);
}
}

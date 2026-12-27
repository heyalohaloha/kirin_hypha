#include "LiveCompareMatch.h"
#include "LiveCompareWindows.h"

#include "kirin_hypha_reference_ffi.h"
#include "kirin_hypha_display_ffi.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace hypha::live_compare
{
namespace
{
bool analyse (const std::vector<float>& post, const std::vector<float>& pre, std::int64_t frames,
              std::uint32_t sampleRate, MatchResult& result)
{
    KirinReferenceGainFacts active {};
    if (kirin_hypha_analyze_reference_gain (post.data(), pre.data(), static_cast<std::size_t> (frames),
                                            sampleRate, 2, &active))
    {
        result.measuredDb = active.paired_loudness_delta_median_millilu / 1000.0;
        result.postPeakDbtp = active.a_cue_true_peak_millidbtp / 1000.0;
        result.prePeakDbtp = active.b_cue_true_peak_millidbtp / 1000.0;
        result.analysisUnits = active.paired_block_count;
        return true;
    }
    KirinTrackEventGainFacts events {};
    if (kirin_hypha_analyze_track_event_gain (post.data(), pre.data(), static_cast<std::size_t> (frames),
                                              sampleRate, 2, &events))
    {
        result.measuredDb = events.paired_energy_delta_millidb / 1000.0;
        result.postPeakDbtp = events.post_cue_true_peak_millidbtp / 1000.0;
        result.prePeakDbtp = events.pre_cue_true_peak_millidbtp / 1000.0;
        result.analysisUnits = events.paired_window_count;
        return true;
    }
    return false;
}
}

MatchPlan planMatch (const MatchResult& result, double heldPostDb) noexcept
{
    MatchPlan plan;
    plan.failure = result.failure;
    if (! result.ok()) return plan;
    if (! std::isfinite (heldPostDb) || heldPostDb > 0.0
        || ! std::isfinite (result.measuredDb) || ! std::isfinite (result.prePeakDbtp)
        || ! std::isfinite (result.ceilingDbtp))
    {
        plan.failure = MatchFailure::invalidPlan;
        return plan;
    }
    plan.measuredSeconds = std::isfinite (result.seconds) && result.seconds > 0.0 ? result.seconds : 0.0;
    plan.prePeakDbtp = result.prePeakDbtp;
    plan.generation = result.generation;
    plan.generationBound = result.generationBound;
    plan.proof = result.proof; plan.preRun = result.preRun; plan.proofBound = result.proofBound;
    plan.wholeOwner = result.wholeOwner; plan.wholeOwnerBound = result.wholeOwnerBound;
    plan.wholePreClock = result.wholePreClock;
    plan.compensationProof = result.compensationProof; plan.compensationProofBound = result.compensationProofBound;
    plan.ceilingDbtp = result.ceilingDbtp;
    const double held = std::min (0.0, heldPostDb);
    const double needed = result.measuredDb + held; // POST already sounds `held` dB quieter
    plan.neededPreGainDb = needed;
    plan.postGainDb = held;
    if (needed <= 0.0 || result.prePeakDbtp + needed <= result.ceilingDbtp + 1.0e-9)
    {
        plan.preGainDb = needed;
        plan.failure = validateMatchPlan (plan, MatchChoice::basis);
        return plan;
    }
    plan.needsApproval = true;
    plan.lowerPostGainDb = held - needed;
    plan.limitedPreGainDb = std::max (0.0, result.ceilingDbtp - result.prePeakDbtp);
    plan.preGainDb = plan.limitedPreGainDb;
    plan.failure = validateMatchPlan (plan, MatchChoice::lowerPost);
    return plan;
}

MatchFailure validateMatchPlan (const MatchPlan& plan, MatchChoice choice) noexcept
{
    if (plan.failure != MatchFailure::none) return plan.failure;
    if (plan.needsApproval == (choice == MatchChoice::basis)
        || (choice != MatchChoice::basis && choice != MatchChoice::lowerPost && choice != MatchChoice::limitPre)
        || ! std::isfinite (plan.preGainDb) || ! std::isfinite (plan.lowerPostGainDb)
        || ! std::isfinite (plan.postGainDb) || ! std::isfinite (plan.ceilingDbtp)
        || plan.lowerPostGainDb > 0.0 || plan.postGainDb > 0.0)
        return MatchFailure::invalidPlan;
    // The approval publishes a float linear ceiling, not the finite double dB value itself.
    const auto ceiling = static_cast<float> (std::pow (10.0, plan.ceilingDbtp / 20.0));
    if (! std::isfinite (ceiling) || ceiling <= 0.0f) return MatchFailure::invalidPlan;
    if (std::abs (plan.preGainDb) > maximumMatchDb || plan.lowerPostGainDb < -maximumMatchDb
        || plan.postGainDb < -maximumMatchDb)
        return MatchFailure::outOfRange;
    return MatchFailure::none;
}

FollowStep followStep (const MatchResult& result, double heldPostDb, double approvedPreDb, double ceilingDbtp,
                       double currentPreDb, double peakSoFarDbtp) noexcept
{
    FollowStep step;
    step.peakDbtp = peakSoFarDbtp;
    if (! result.ok() || ! std::isfinite (result.measuredDb) || ! std::isfinite (result.prePeakDbtp)
        || ! std::isfinite (heldPostDb) || ! std::isfinite (approvedPreDb) || ! std::isfinite (ceilingDbtp)
        || ! std::isfinite (currentPreDb) || ! (peakSoFarDbtp < std::numeric_limits<double>::infinity()))
        return step;
    step.peakDbtp = std::max (peakSoFarDbtp, result.prePeakDbtp);
    const double needed = result.measuredDb + std::min (0.0, heldPostDb);
    const double ranged = std::clamp (needed, -maximumMatchDb, maximumMatchDb);
    const double lowest = std::max (approvedPreDb - followReachDb, -maximumMatchDb);
    const double highest = std::min (approvedPreDb + followReachDb, maximumMatchDb);
    const double reached = std::clamp (ranged, std::min (lowest, highest), highest);
    // The ceiling wins over the reach: a loud passage may take PRE lower than the reach allows.
    const double ceilingGain = ceilingDbtp - step.peakDbtp;
    const double target = std::max (std::min (reached, ceilingGain), -maximumMatchDb);
    if (target < reached - 1.0e-9 && target < needed - 1.0e-9) step.limit = FollowLimit::ceiling;
    else if (std::fabs (ranged - needed) > 1.0e-9) step.limit = FollowLimit::range;
    else if (std::fabs (target - needed) > 1.0e-9) step.limit = FollowLimit::reach;
    const bool overCeiling = currentPreDb > ceilingGain + 1.0e-9;
    if (overCeiling || std::fabs (target - currentPreDb) >= followToleranceDb)
    {
        step.action = FollowAction::move;
        step.preGainDb = target;
    }
    if (step.limit != FollowLimit::none)
        step.shortDb = needed - (step.action == FollowAction::move ? target : currentPreDb);
    return step;
}

MatchResult computeMatch (const Ring& ring, const PostRenderer& renderer, std::uint32_t sampleRate,
                          double maximumSeconds, double minimumSeconds)
{
    MatchResult result;
    if (! kirin_hypha_metric_rate_supported (sampleRate, 2)) { result.failure = MatchFailure::unsupportedRate; return result; }
    const auto view = renderer.historyView();
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (duringLiveMatchReadLeaseForTest) duringLiveMatchReadLeaseForTest (false);
   #endif
    if (view.samples == nullptr || ! view.kValid)
        return result;
    const auto available = std::min (view.end - view.start, view.frames - 1);
    const auto wanted = static_cast<std::int64_t> (maximumSeconds * sampleRate);
    const auto frames = std::min (available, wanted);
    if (frames < static_cast<std::int64_t> (minimumSeconds * sampleRate))
    {
        result.failure = MatchFailure::tooShort;
        return result;
    }
    const auto postStart = view.end - frames;
    std::vector<float> post (static_cast<std::size_t> (frames) * 2), pre (post.size());
    copyPostHistory (view, postStart, frames, post);
    // The history must not have advanced past the window while it was copied.
    if (! copyPreRing (ring, postStart - view.k, frames, pre, view.preRun)
        || ! renderer.historyStillValid (view, postStart))
    {
        result.failure = MatchFailure::overwritten;
        return result;
    }
    if (! analyse (post, pre, frames, sampleRate, result))
    {
        // Only named UI may use this optional hint. Failure/action and the
        // exact PATH proof used on successful MATCH remain unchanged.
        if (renderer.historyStillValid (view, postStart)
            && ring.header.run.load (std::memory_order_acquire) == view.preRun)
        {
            const auto hint = finiteSignalHint (pre.data(), post.data(), pre.size());
            if (renderer.historyStillValid (view, postStart)
                && ring.header.run.load (std::memory_order_acquire) == view.preRun)
                result.signalHint = hint;
        }
        result.failure = MatchFailure::notEnoughSignal;
        return result;
    }
    if (! renderer.historyStillValid (view, postStart)
        || ring.header.run.load (std::memory_order_acquire) != view.preRun)
    {
        result.failure = MatchFailure::stale;
        return result;
    }
    result.compensationProof = view.compensationProof; result.compensationProofBound = true;
    result.proof = view.proof; result.preRun = view.preRun; result.proofBound = true;
    result.seconds = static_cast<double> (frames) / sampleRate;
    result.ceilingDbtp = std::max ({ -1.0, result.postPeakDbtp, result.prePeakDbtp });
    result.failure = std::isfinite (result.measuredDb) && std::fabs (result.measuredDb) <= maximumMatchDb
        ? MatchFailure::none : MatchFailure::outOfRange;
    return result;
}

double ceilingCappedGainDb (double gainDb, double ceilingDbtp, double peakDbtp) noexcept
{
    if (! (gainDb > 0.0)) return gainDb;
    const double room = ceilingDbtp - peakDbtp;
    return std::isfinite (room) ? std::min (gainDb, std::max (0.0, room)) : 0.0;
}
}

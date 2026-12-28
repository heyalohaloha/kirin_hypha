#pragma once

#include "LiveCompareSession.h"
#include "LiveCompareGainApproval.h"
#include "MatchSignalNotice.h"

#include <cstdint>

namespace hypha::live_compare
{
#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
// Called from inside the measurement that was chosen, while it holds its counted read:
// true from ALL PLAYED (measureWholeLiveMatch), false from LAST 4 s (computeMatch).
inline void (*duringLiveMatchReadLeaseForTest)(bool whole) = nullptr;
#endif
enum class MatchFailure : std::uint8_t
{
    none,
    notProven,       // K is not valid for the latest block
    tooShort,        // less than minimumSeconds of contiguous, proven history
    overwritten,     // PRE or POST moved past the window while it was copied
    notEnoughSignal, // neither gain policy found enough paired active signal
    outOfRange,      // the final gain (including held POST) is beyond maximumMatchDb
    stale,           // remeasure on the current session; never reuse an old approval
    invalidPlan,     // malformed plan; no gain is applied
    wholeSpanLost,   // ALL PLAYED has a permanent hole until a fresh measurement epoch
    unsupportedRate  // no loudness or TP fact at this rate
};

// ALL PLAYED's proofs are distinct from the legacy LAST 4 history contract.
inline bool wholeProofCurrent(const Ring& ring, const PostRenderer::HistoryView& view) noexcept
{
    return view.kValid && ring.header.ownerClosed.load(std::memory_order_acquire) == 0
        && ring.header.run.load(std::memory_order_acquire) == view.preRun
        && ring.header.timing.generation.load(std::memory_order_acquire) == view.preClock;
}
// A MATCH never moves either side by more than this (the TRACK/STEM gate of Local Blind).
constexpr double maximumMatchDb = 24.0;

// What one MATCH measured over the aligned window. The ceiling is C = max(-1 dBTP, POST true
// peak, PRE true peak), the observed-TP basis of Local Blind (INV-S24).
struct MatchResult
{
    MatchFailure failure = MatchFailure::notProven;
    double measuredDb = 0.0;   // POST loudness minus PRE loudness
    double prePeakDbtp = 0.0, postPeakDbtp = 0.0;
    double ceilingDbtp = 0.0;
    std::uint64_t analysisUnits = 0;
    double seconds = 0.0;
    std::uint64_t generation = 0;
    bool generationBound = false; // processor-measured plans must stay on the same continuous session
    std::uint64_t proof = 0, preRun = 0;
    bool proofBound = false;
    GainIdentity wholeOwner {};
    std::uint64_t wholePreClock = 0;
    bool wholeOwnerBound = false;
    std::uint64_t compensationProof = 0;
    bool compensationProofBound = false;
    SignalHint signalHint = SignalHint::unknown;
    bool ok() const noexcept { return failure == MatchFailure::none; }
};

// The gains a MATCH asks for, given the POST attenuation the user already approved (heldPostDb,
// never above 0). On the POST basis PRE takes the whole remaining difference. When that would
// raise PRE's true peak above C the user chooses, as in Local Blind: lower POST instead, PRE
// staying at its level, or raise PRE only up to C and hear the rest as TP LIMIT. Nothing is
// clamped without that choice, and a MATCH never raises POST.
struct MatchPlan
{
    MatchFailure failure = MatchFailure::none;
    double preGainDb = 0.0, postGainDb = 0.0; // POST basis, when no choice is needed
    bool needsApproval = false;
    double neededPreGainDb = 0.0;             // what PRE would need on the POST basis
    double lowerPostGainDb = 0.0;             // approved: PRE at 0 dB, POST at this
    double limitedPreGainDb = 0.0;            // declined: PRE at this, POST held
    bool remeasured = false; // measured again after a refused press: never applied by itself
    double ceilingDbtp = 0.0;
    double prePeakDbtp = 0.0;                 // the window MATCH measured; AUTO's loudest PRE starts here
    std::uint64_t generation = 0;
    bool generationBound = false;
    std::uint64_t proof = 0, preRun = 0;
    bool proofBound = false;
    GainIdentity wholeOwner {};
    std::uint64_t wholePreClock = 0;
    bool wholeOwnerBound = false;
    std::uint64_t compensationProof = 0;
    bool compensationProofBound = false;
    double measuredSeconds = 0.0; // proven paired audio, not wall time while MATCH waits
    SignalHint signalHint = SignalHint::unknown;
    std::uint64_t signalHintGeneration = 0; // wording only, never a gain plan identity
};

MatchPlan planMatch (const MatchResult&, double heldPostDb) noexcept;

// What the user chose for a plan that needs approval; `basis` for a plan that does not.
enum class MatchChoice : std::uint8_t { basis, lowerPost, limitPre };

MatchFailure validateMatchPlan (const MatchPlan&, MatchChoice) noexcept;
// Why an apply was refused as stale. Named for the diagnostic line and for what the editor does next.
enum class MatchStale : std::uint8_t
{ none, formatLock, formatChange, session, proof, postLowered, ownerChanged, compensation, gainLease, ringReader };
struct MatchApplication
{
    MatchFailure failure = MatchFailure::none;
    MatchStale stale = MatchStale::none;
    operator bool() const noexcept { return failure == MatchFailure::none; }
};

// INV-LC16, AUTO after an explicit MATCH. The plan's experimental values (6.2) until listening
// decides them: a step a second, 0.5 dB of tolerance, at most 6 dB from the MATCH.
constexpr double followIntervalSeconds = 1.0;
constexpr double followToleranceDb = 0.5;
constexpr double followReachDb = 6.0;

enum class FollowAction : std::uint8_t
{
    keep, // within the tolerance, or nothing measured (silence keeps the gain)
    move  // PRE moves to preGainDb
};

// What holds PRE short of the match. AUTO goes to the limit and keeps following.
enum class FollowLimit : std::uint8_t
{
    none,
    ceiling, // the ceiling the MATCH approved; AUTO never raises it
    reach,   // followReachDb from the MATCH
    range    // maximumMatchDb, the most any MATCH applies
};

struct FollowStep
{
    FollowAction action = FollowAction::keep;
    double preGainDb = 0.0;
    FollowLimit limit = FollowLimit::none;
    double shortDb = 0.0; // the match minus the gain PRE ends on: above 0, PRE stays quieter than POST
    double peakDbtp = 0.0; // the loudest PRE so far; keep it for the next step
};

// One AUTO step from a fresh measurement on the POST basis: PRE takes the difference that remains
// with POST at its approved attenuation (heldPostDb, 0 or below). approvedPreDb and ceilingDbtp are
// the last explicit MATCH's; POST never moves. peakSoFarDbtp is the loudest PRE since that MATCH: the
// ceiling holds PRE down from it, so a quiet window does not raise PRE back up.
FollowStep followStep (const MatchResult&, double heldPostDb, double approvedPreDb, double ceilingDbtp,
                       double currentPreDb, double peakSoFarDbtp) noexcept;

// MATCH on (INV-LC13): a raised PRE gain kept at MATCH off, capped so PRE's loudest true peak known now
// (peakDbtp) stays at or under the ceiling that MATCH approved. Never below unity: Hypha only limits what it adds.
double ceilingCappedGainDb (double gainDb, double ceilingDbtp, double peakDbtp) noexcept;

// Non-RT (message thread). Aligns the latest window of POST's input history with PRE's ring through
// the proven K and measures it with the Local Blind gain policies (BS.1770 loudness, cue true peak).
MatchResult computeMatch (const Ring& ring, const PostRenderer& renderer, std::uint32_t sampleRate,
                          double maximumSeconds = 4.0, double minimumSeconds = 3.0);
}

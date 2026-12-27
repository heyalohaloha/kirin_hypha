#pragma once
#include <array>
#include <algorithm>
#include "../local_blind/CountedPublicationSlot.h"

#include <mutex>

#include "../local_blind/RtPublicationSlot.h"
#include "AaxChunkPosition.h"
#include "LiveCompareAaxGroup.h"
#include "LiveCompareClock.h"
#include "LiveCompareMatch.h"
#include "LiveCompareOffset.h"
#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
#include "LiveComparePinResult.h"
#endif
#include "LiveComparePreAlign.h"
#include "LiveCompareSession.h"
#include "LiveCompareSharedRing.h"
#include "LiveCompareCompletion.h"
#include "LiveBlindSession.h"
#include "LiveBlindHearing.h"
#include "LiveBlindReaperDelay.h"
#include "LiveCompareAuthority.h"
#include "LiveCompareTimingPreparation.h"
#include "LiveCompareReentry.h"
#include "CandidateProcessorState.h"
#include "LiveCompareGainApproval.h"
#include "LiveBlindPreparation.h"
#include "LiveCompareContentHold.h"
#include "LiveCompareWaitNotice.h"
#include "W5WatchLane.h"
#include "ReaperWatchFlush.h"
#include "LiveCompareLoopGuidance.h"
#include "RecordLoopWrapWitness.h"
#include "ReaperChainStatus.h"
#include "../chain_trace/ChainTraceWriter.h"

#include <atomic>
#include <cstdint>

namespace hypha::live_blind_ui { struct TrialMemory; }
namespace hypha::live_compare
{
enum class BlindStage { idle, preparing, approval, settling, active, invalidated, finishing, failed };
// The format the measured results belong to (AUTO list, SIGNAL file). The number moves only when
// rate, channel order or block size differ from the prepare before. Never touched by the audio thread.
struct ResultFormat
{
    std::atomic<std::uint64_t> number { 0 };
    double rate = 0;
    int block = 0;
    std::array<std::uint8_t, 16> roles {};
    std::size_t channels = 0;
    template <class Roles> void prepared (double newRate, const Roles& newRoles, int newBlock) noexcept
    {
        const auto count = std::min (newRoles.size(), roles.size());
        if (number.load (std::memory_order_relaxed) != 0 && newRate == rate && newBlock == block && newRoles.size() == channels
            && std::equal (newRoles.begin(), newRoles.begin() + count, roles.begin())) return;
        rate = newRate, block = newBlock, channels = newRoles.size();
        std::copy_n (newRoles.begin(), count, roles.begin());
        number.fetch_add (1, std::memory_order_release);
    }
};

struct LiveBlindStatus
{
    BlindStage stage = BlindStage::idle;
    BlindView trial;
    MatchFailure waiting = MatchFailure::notProven;
    double lowerPostDb = 0.0;
    std::uint64_t generation = 0;
    RecoveryReason reason = RecoveryReason::none;
    RecoveryReason observation = RecoveryReason::none;
    bool contentHeld = false, compensationOff = false, timingUnavailable = false;
    bool contentUnmeasured = false; // INV-LC28: the bounded wait ended unconfirmed; PRE plays at K, told
    bool contentNotRemeasured = false; // INV-LC28: PRE plays at K plus the kept correction, told
    bool contentUnapplied = false; // INV-LC28: a settled delay BLIND has not moved PRE to yet, told
    std::int64_t contentLagFrames = 0; // INV-LC10 notice: positive when PRE is late
    double contentNoticeMs = 0.0;      // the last notice in this trial, for the RESULT only
    LoopPairingBlock loopBlock = LoopPairingBlock::none;
    ReaperChainRestriction reaperRestriction = ReaperChainRestriction::none;
    bool prolongedWait = false, signalWait = false;
    bool candidate = false, candidateBypassed = false, candidateHostInactive = false;
    int matchSecondsRemaining = 0;
    bool clockUnavailable = false;  // the host reports neither a continuous clock nor output latency: PRE cannot be heard
};

struct Status
{
    bool finishing = false, matched = false, matchLimited = false, matchReady = false, matchHeld = false;
    bool matchOff = false; // MATCH turned off in this LISTEN; MATCH turns the same match on again
    float postActual = 1.0f;
    std::uint64_t sessionGeneration = 0;
    bool active = false;
    bool preSelected = false;
    bool preAudible = false;
    bool preWaiting = false;  // PRE selected, POST sounding because correspondence is not proven
    bool interrupted = false; // offline render or bypass ended the session; select PRE again
    bool timingReentryPending = false;
    bool timingUnavailable = false;
    LoopPairingBlock loopBlock = LoopPairingBlock::none;
    ReaperChainRestriction reaperRestriction = ReaperChainRestriction::none;
    // The audio clock is missing and this host has reported neither a continuous clock nor its
    // output latency since this instance began: PRE cannot be heard here, and stop/play will not help.
    bool prolongedWait = false, signalWait = false;
    bool clockUnavailable = false;
    Verdict verdict = Verdict::noClock;
    float gain = 1.0f;
    float postTarget = 1.0f;  // approved POST attenuation, held after the session until RETURN
    bool contentHeld = false; // INV-LC10: a strong estimate the clock cannot act on; PRE still sounds at K
    bool contentUnmeasured = false; // INV-LC28: no position confirmed by the bound; PRE plays at K, told
    bool contentNotRemeasured = false; // INV-LC28: no position confirmed by the bound; the kept correction plays
    bool contentUnapplied = false; // INV-LC28, BLIND: a settled delay waits for the listener to hear both sources
    std::int64_t contentJumpLagFrames = 0; // the settled offset of that notice; zero without one
    bool compensationOff = false; // INV-LC8: the host's delay compensation is off
    RecoveryReason reason = RecoveryReason::none; // retained first failure, never a current blocker
    RecoveryReason observation = RecoveryReason::none;
};

// MATCH on/off (INV-LC13): whether it turned, the PRE gain it left, and how far a kept boost stays under
// the match because PRE's true peak now reaches the approved ceiling (0 when it does not).
struct MatchToggle
{
    bool turned = false;
    bool needsFreshPeak = false;
    double gainDb = 0.0, shortDb = 0.0, peakDbtp = 0.0;
};

// Everything one processor owns for the live compare. PRE uses the ring and the feeder; POST uses
// the ring and the renderer. The message thread publishes and retires the mapping; the Audio
// Thread reads it only through the slot and publishes its observations through the atomics.
struct ProcessorState
{
    std::unique_ptr<chain_trace::Recorder> trace = chain_trace::Recorder::fromEnvironment();
    Authority authority;
    CandidateProcessorState candidate;
    std::atomic<std::uint64_t> restoreServiced { 0 }; // message thread retires the revoked session
    std::shared_ptr<live_blind_ui::TrialMemory> blindTrialMemory; // message thread only, never saved
    std::atomic<std::uint64_t> pairRevocationGeneration { 0 };
    Completion completion;
    // INV-LC14: the last POST callback's wall time, and each return the message thread finished in a quiet.
    std::atomic<std::uint64_t> lastCallbackNanos { 0 }, quietReturn { 0 };
    std::uint64_t quietReturnSeen = 0; // Audio Thread only
    WaitNotice waitNotice;
    BlindSession blind;
    BlindPreparation blindTiming;
    NamedSelection selection;
    NamedReentry reentry; // Audio Thread only; no output/Blind authority
    GainApproval gainApproval; // all fields covered by gainRevision
    std::atomic<std::uint64_t> sessionGeneration { 0 }, gainRevision { 0 }, gainReceipt { 0 };
    std::atomic<std::uint64_t> blindGainRevision { 0 }; // trial's approved tuple, not a UI inference
    std::uint64_t blindInheritedGainRevision = 0; // non-RT: only the applied LISTEN tuple seen at BLIND entry
    // Audio Thread only: the ratio a BLIND trial (epoch) took on the gain revision it met the ceiling
    // with (PRE back at unity, POST lowered as much), until the audio thread commits it as a new
    // revision. `post` is that lowered POST target: a gain writer landing first never raises POST.
    struct BlindLevel
    {
        std::uint32_t epoch = 0;
        std::uint64_t revision = 0;
        float shift = 1.0f, post = 1.0f;
        bool pending() const noexcept { return shift < 1.0f; }
    } blindLevel;
    std::atomic<std::uint64_t> blindTimingRequest { 0 }, blindTimingAuthority { 0 };
    std::atomic<std::uint64_t> blindTimingReceipt { 0 };
    std::uint64_t blindTimingSeen = 0; // Audio Thread only
    void cancelTimingAdmission() noexcept // message thread; old pending requests cannot be adopted
    {
        blindTimingAuthority.store (UINT64_MAX, std::memory_order_relaxed); // never a permitted ticket
        blindTimingRequest.fetch_add (1, std::memory_order_release);
    }
    std::atomic<bool> timingReentryPending { false };
    std::atomic<bool> matched { false }, matchLimited { false };
    std::atomic<bool> matchRetained { false }; // fixed gains remain, independently of current proof
    // MATCH on/off: what MATCH off kept for MATCH on, and POST's level when this LISTEN began (message
    // thread only). A new MATCH, END and a new LISTEN forget it.
    struct MatchMemory
    {
        float pre = 1.0f, post = 1.0f, ceiling = 1.0f;
        bool limited = false;
        double peakDbtp = 0.0; // PRE's loudest true peak known to the MATCH (the evidence its gain was checked on)
        GainIdentity identity;
    } matchMemory;
    float listenBasePost = 1.0f;
    double matchPeakDbtp = 0.0; // the last MATCH's PRE true peak (message thread)
    GainSnapshot lastGains;     // Audio Thread only: the last whole tuple, kept while a writer holds the revision
    std::atomic<bool> matchOff { false };
    std::atomic<std::uint32_t> matchRun { 0 };
    std::atomic<float> postActual { 1.0f };
    BlindStage blindStage = BlindStage::idle; // message thread only
    RecoveryReason blindPreparationReason = RecoveryReason::none;
    MatchFailure blindWaiting = MatchFailure::notProven;
    MatchPlan blindPlan;
    std::uint64_t blindPreparation = 0, finishServiced = 0;
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> blindScope { 0 };
    std::int64_t blindMeasuredEnd = 0;
    // BLIND's own MATCH may wait for 30 s of playback (as the Reference alignment does); stopped time is
    // the user's to take. playedFrames: non-offline playing POST frames (Audio Thread); blindPlayedFrom:
    // that count as the trial began (message thread).
    std::atomic<std::uint64_t> playedFrames { 0 };
    std::uint64_t blindPlayedFrom = 0;
    std::uint32_t blindApprovalRun = 0;
    std::atomic<std::uint64_t> timelineGeneration { 0 };
    std::atomic<std::uint64_t> matchGeneration { 0 };
    std::uint64_t blindApprovalTimeline = 0;
    local_blind::CountedPublicationSlot<SharedRingMapping> ring;
    std::atomic<bool> preRingMissing { false }; // PRE wants a ring that could not be published
    double preRingRetryAtMs = 0.0;              // handleLock
    PreFeeder feeder;
    PairedAnalysisClock analysisClock;
    CertifiedProjectAnalysisClock projectAnalysisClock;
    W5WatchLane w5Watch;
    W5CallbackFacts w5Facts; // Audio Thread only
    PostRenderer renderer;
    ContinuousClock clock;
    AaxChunkPosition chunkPosition; // Audio Thread only
    std::atomic<std::uint64_t> formatGeneration { 0 }; // each prepare; a chunk proof ends with its format
    ResultFormat resultFormat; // kept by a prepare of the same format
    std::uint64_t formatSeen = 0;                      // Audio Thread only
    GapDetector gaps;
    ReaperCallbackContinuity reaperContinuity;
    ReaperWatchFlush watchFlush;
    std::atomic<std::uint8_t> clockAuthority { 0 }; // prepareToPlay also races the W5 message-thread poll
    std::uint32_t maximumDelaySamples = 0; // certified host bound, never a measured guess
    TimingPreparation preparation;
    ChainTimingMeter chain; // POST, display only: the host work between PRE's callback and its own
    std::atomic<bool> sessionActive { false }; // user session, independent of the ring's fade/ramp lease
    std::atomic<std::uint64_t> listenSession { 0 }; // moves only when LISTEN starts or ends, never on a loop or a gap
    std::atomic<bool> preAudible { false };
    std::atomic<bool> preWaiting { false };
    std::atomic<bool> preWaitSeen { false }; // any waiting block since the editor last looked
    std::atomic<float> gain { 1.0f };
    std::atomic<std::uint8_t> verdict { 0 };
    std::atomic<RecoveryReason> observationReason { RecoveryReason::none };
    PostLevel postLevel;                      // Audio Thread; the message thread configures it
    std::atomic<float> postTarget { 1.0f };   // approved POST attenuation (linear, at most 1)
    std::atomic<float> ceilingLinear { 1.0f }; // PRE guard fixed at MATCH, 10^(C/20)
    std::atomic<bool> guardTripped { false };
    // Message-thread request survives editor closure; output authority is never serialized.
    bool namedMatchPending = false, namedMatchReady = false, namedMatchApplied = false, namedMatchConfirm = false;
    std::uint64_t namedMatchNext = 0, namedMatchAuthority = 0, namedMatchSince = 0, blindMatchSince = 0;
    MatchFailure namedMatchWaiting = MatchFailure::none;
    SignalHint namedMatchSignalHint = SignalHint::unknown;
    std::uint64_t namedMatchSignalHintGeneration = 0;
    MatchPlan namedMatchPlan;
    OffsetMonitor contentMonitor;
    OffsetMonitor::Step contentStep;
    bool contentDoubt = false; // message thread, INV-LC7: a window since did not confirm the settled position
    std::uint32_t contentMonitorRun = 0;
    std::uint64_t contentMonitorNext = 0, contentAlignRevision = 0;
    std::uint64_t holdEvidenceAt = 0;             // message thread: the last confident window for a notice (INV-LC10)
    double blindContentNoticeMs = 0.0;            // message thread: the last notice since this BLIND began
    std::atomic<bool> candidateUnconfirmed { false }; // a real window confirmed no position for A
    // INV-LC28, message thread, in memory only: the one owner of PRE's alignment state (the kept
    // correction with its K, pair, format, PRE owner and host conditions, and what is told).
    hypha::live_compare::PreAlignState preAlign;
    hypha::live_compare::BlindHeardBoth blindHeard; // message thread
    hypha::live_compare::BlindHearingFrames blindHearing; // actual audio receipts, tied to request generations
    hypha::live_compare::BlindReaperDelay blindReaperDelay;
    hypha::live_compare::BlindAnswerPosition blindAnswerPosition (std::uint64_t heardCorrection) const noexcept
    {
        const auto& clock = renderer.alignState().readiness;
        const bool pending = clock.hearingProofPending();
        return { clock.hearingPosition(), blindReaperDelay.correction (heardCorrection), pending || clock.hearingProofPending() };
    }
    hypha::live_compare::BlindAnswerPosition blindAnswerPosition() const noexcept
    { return blindAnswerPosition (blindHearing.generation()); }
    std::atomic<std::uint64_t> alignConditions { 0 }; // Audio Thread: the A/B host conditions' fingerprint
    std::int64_t offsetCenter = 0;                // message thread: where the fine search looks (INV-LC7)
    std::uint64_t wideSearchNext = 0;             // message thread: at most one wide search a second
    OffsetWindow contentWindow;
    ContentHold contentHold;      // INV-LC10: a status-line notice; never changes the output
    std::atomic<std::int64_t> contentJumpLagFrames { 0 }; // published before contentHold
    std::atomic<std::uint32_t> playbackRun { 0 }; // counts stop-to-play transitions
    OffsetEstimate offsetFacts, contentJumpFacts; // message thread, diagnostic only; never saved
    std::atomic<bool> autoAlign { true };         // INV-LC28; saved only when off
    std::atomic<bool> wholeMatchPreferred { false };
    std::atomic<bool> listenPre { false };        // the side LISTEN last chose (INV-LC4); saved only when PRE
    std::atomic<std::uint64_t> alignFormat { 0 }, alignPreference { 0 }, alignPeer { 0 };
    AlignmentConditions alignmentConditions; // Audio Thread only
    AlignContext alignServiced;                  // message thread: the monitor's pair and format
    std::uint64_t alignPreferenceSeen = 0;
    AlignContext alignContext() const noexcept
    { const auto mapping = ring.borrowControl(); return alignContext (mapping != nullptr ? mapping->ring() : nullptr); }
    AlignContext alignContext (const Ring* source) const noexcept
    {
        const AlignContext context { authority.ticket(), alignFormat.load (std::memory_order_acquire) };
        return source != nullptr ? alignOwner (context, *source) : context;
    }
    std::atomic<std::uint64_t> hostResetGeneration { 0 };
    std::uint64_t hostResetSeen = 0, stopSeen = 1; // Audio Thread only
    bool wasPlaying = false;                      // Audio Thread only
    std::recursive_mutex matchCommitLock; // non-RT: host compensation publication vs final MATCH approval
    std::atomic<std::uint64_t> compensationState { 0 }; // INV-LC8: revision and low OFF bit published atomically
    std::uint64_t compensationSeen = 0;
    bool compensationWasOff = false;              // Audio Thread only
    // Shared callback result for analysis, LISTEN and BLIND; never persisted.
    std::atomic<LoopPairingBlock> loopBlock { LoopPairingBlock::none };
    RecordLoopWrapWitness recordLoopWrap; // Audio Thread: a captured callback begins the host's LOOP wrap
    // Host capability, for guidance only and never a proof: whether any callback of this instance
    // carried a continuous clock, and whether the host ever reported its output presentation
    // latency (the read path in PluginProcessorHostClock.cpp). A host that supplies neither
    // cannot verify PRE timing, so a missing clock there is not a transient to restart out of.
    std::atomic<bool> clockSeen { false }, outputLatencySeen { false };
    AaxGroupMembership aaxGroup;                  // INV-LC9: the host's AAX instance group
    // INV-LC16: AUTO rests while no window shows it (message thread only); the same session continues it.
    // The rest is bound to the LISTEN (listenSession) and to the restore and pair ticket, not to sessionGeneration.
    struct AutoRest { bool on = false; double approvedPreDb = 0.0, ceilingDbtp = 0.0; std::uint64_t session = 0, ticket = 0; double peakDbtp = 0.0; bool matchKnown = false; } autoRest;
    bool realtimeBounceNoticeGiven = false;  // message thread only: said once per plug-in (realtimeBounceNotice)
};
}

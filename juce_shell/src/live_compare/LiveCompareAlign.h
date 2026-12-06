#pragma once
#include "LiveCompareRing.h"
#include "LiveCompareAlignWatch.h"
#include "LiveCompareAlignConditions.h"

#include <cstdint>
#include <cmath>
#include <limits>

namespace hypha::live_compare
{
// INV-LC28. Content moves only the audition's PRE address. K remains the clocks' proof,
// including an arbitrary 64-bit difference between the instances' clock origins.
// A recalibrated origin changes K. Content delay is retained only within its alignment context.
struct AlignValue
{
    std::int64_t frames = 0;
    bool verifySamples = false; // a repeated waveform has no unique address: check each output block
    bool operator== (const AlignValue& other) const noexcept
    { return frames == other.frames && verifySamples == other.verifySamples; }
    bool operator!= (const AlignValue& other) const noexcept { return ! (*this == other); }
};

inline AlignValue alignValue (std::int64_t lagFrames) noexcept
{
    // PRE late is not available yet. Actual address/run/write bounds are checked by the reader.
    if (lagFrames >= -1 || lagFrames <= -static_cast<std::int64_t> (ringCapacityFrames)) return {};
    return { -lagFrames };
}

inline bool alignedReadStart (std::int64_t clock, std::int64_t k, AlignValue value, std::int64_t& start) noexcept
{ return checkedClockSubtract (clock, k, start) && checkedClockSubtract (start, value.frames, start); }

inline AlignContext alignOwner (AlignContext context, const Ring& ring) noexcept
{
    context.ownerA = ring.header.timing.ownerA.load (std::memory_order_acquire);
    context.ownerB = ring.header.timing.ownerB.load (std::memory_order_acquire);
    return context;
}

// INV-LC28: K moved by the kept amount, within the estimates' agreement: the host now compensates
// that delay itself, so the kept correction has nothing left to add (it would play PRE late). Any
// other change of K (a buffer size, a re-calibrated clock origin) leaves the kept correction valid.
inline bool hostTookOver (AlignValue kept, std::int64_t keptK, std::int64_t k, std::int64_t agreement) noexcept
{
    std::int64_t moved = 0, rest = 0;
    return kept.frames > 0 && checkedClockSubtract (k, keptK, moved) && checkedClockSubtract (moved, kept.frames, rest)
        && rest >= -agreement && rest <= agreement;
}

// INV-LC28: what is told once a wait ended without a position. unserved: a short correction's hold
// ended and PRE (A) plays at K until its run serves it. One rule for LISTEN, BLIND and A/B.
struct AlignNotice { bool unmeasured = false, notRemeasured = false, unapplied = false; };
inline AlignNotice alignNotice (bool unserved, bool unmeasured, bool notRemeasured) noexcept
{ return { unserved || unmeasured, ! unserved && notRemeasured }; }

// The clocks alone prove PRE's path at this block: K is valid and only the PCM range at one address
// (writing, before the run, not written, overwritten, torn) may have refused it.
template <typename Decision> bool alignClockProven (const Decision& decision) noexcept
{
    using V = decltype (decision.verdict);
    return decision.kValid && (decision.verdict == V::accepted || (decision.verdict >= V::writing && decision.verdict <= V::torn));
}

struct AlignPlayback
{
    AlignContext context;
    bool enabled = true, outputAllowed = true, verify = false;
    PreAlignHost host {}; std::uint64_t blindCommand = 0; bool firstPreFromPost = false;
};

#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
inline void (*duringAlignPublicationForTest) (std::int64_t) = nullptr;
#endif

// One non-RT writer publishes a complete value and the context captured BEFORE measuring.
// RT takes one bounded snapshot, retaining its current value only on publication contention.
enum class HearingAnswer : std::uint8_t { checked, bounded, unverified };
class AlignRequest
{
public:
    void publish (AlignValue value, AlignContext context, std::uint64_t measuredRevision = 0, bool resend = false, HearingAnswer hearing = HearingAnswer::checked) noexcept
    {
        sequence.fetch_add (1);
       #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
        if (duringAlignPublicationForTest != nullptr) duringAlignPublicationForTest (value.frames);
       #endif
        store (value, context, measuredRevision, resend, hearing);
        sequence.fetch_add (1);
    }
    // The Audio Thread's display copy: the same snapshot, without the non-RT publication window.
    void publishDisplay (AlignValue value, AlignContext context) noexcept
    {
        sequence.fetch_add (1);
        store (value, context, 0, false, HearingAnswer::checked);
        sequence.fetch_add (1);
    }
    AlignValue read (AlignContext context, AlignValue unchanged = AlignValue(),
                     std::uint64_t expectedRevision = 0, bool* current = nullptr,
                     bool retainedCurrent = false, bool* resentOut = nullptr, AlignValue* mirrored = nullptr,
                     bool* whole = nullptr, HearingAnswer* hearing = nullptr) const noexcept
    {
        if (current != nullptr) *current = retainedCurrent;
        if (whole != nullptr) *whole = false;
        if (hearing != nullptr) *hearing = HearingAnswer::unverified;
        const auto before = sequence.load();
        if ((before & 1u) != 0) return unchanged;
        const AlignValue value { frames.load(), verifySamples.load() };
        const auto receipt = flags.load();
        const auto measuredRevision = revision.load();
        const AlignContext measured { authority.load(), format.load(), ownerA.load(), ownerB.load() };
        if (before != sequence.load()) return unchanged;
        if (whole != nullptr) *whole = true;
        if (resentOut != nullptr) *resentOut = (receipt & 1u) != 0;
        if (hearing != nullptr && measured == context && measuredRevision == expectedRevision) *hearing = static_cast<HearingAnswer> (receipt >> 1);
        if (current != nullptr) *current = measured == context && measuredRevision == expectedRevision;
        if (measured == context && measuredRevision != expectedRevision) return unchanged;
        const auto accepted = measured == context ? value : AlignValue {};
        if (mirrored != nullptr) *mirrored = accepted;
        return accepted;
    }
private:
    void store (AlignValue value, AlignContext context, std::uint64_t measuredRevision, bool resend, HearingAnswer hearing) noexcept
    {
        flags.store (static_cast<std::uint8_t> ((resend ? 1u : 0u) | (static_cast<unsigned> (hearing) << 1))); frames.store (value.frames); verifySamples.store (value.verifySamples); revision.store (measuredRevision);
        authority.store (context.authority); format.store (context.format);
        ownerA.store (context.ownerA); ownerB.store (context.ownerB);
    }
    std::atomic<std::uint64_t> sequence { 0 }, revision { 0 }, authority { 0 }, format { 0 }, ownerA { 0 }, ownerB { 0 };
    std::atomic<std::int64_t> frames { 0 };
    std::atomic<bool> verifySamples { false };
    std::atomic<std::uint8_t> flags { 0 }; // resend and spent-service answer in the same snapshot
};
// A repeated pattern can be compared without claiming its absolute position. The same
// block that would sound must match POST, with one positive scale across both channels.
// A changed pattern fails before any fade/output; clocks, PCM bounds and ceiling still gate it.
// eitherPolarity is for PRE at its mapped address, where a polarity change has moved nothing.
inline bool matchingScaledBlock (float* const* post, float* const* pre, int channels, int frames,
                                 bool eitherPolarity = false) noexcept
{
    double postEnergy = 0.0, preEnergy = 0.0, cross = 0.0;
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < frames; ++i)
        {
            const double a = post[ch][i], b = pre[ch][i];
            if (! std::isfinite (a) || ! std::isfinite (b)) return false;
            postEnergy += a * a; preEnergy += b * b; cross += a * b;
        }
    if (postEnergy <= 0.0 && preEnergy <= 0.0) return true;
    if (postEnergy <= 0.0 || preEnergy <= 0.0 || (eitherPolarity ? std::fabs (cross) : cross) <= 0.0) return false;
    const auto scale = cross / preEnergy;
    double error = 0.0;
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < frames; ++i)
        {
            const auto delta = post[ch][i] - scale * pre[ch][i];
            error += delta * delta;
        }
    constexpr double precision = 8.0 * std::numeric_limits<float>::epsilon();
    return error <= postEnergy * precision * precision;
}

// A separate audition check, never a clock proof. Changed clock mapping requests fresh
// content evidence before the retained correction can sound; the value itself is kept.
class AlignReadiness;
#ifdef KIRIN_ALIGN_WATCH_TEST
inline void (*afterAlignWatchReadForTest) (const AlignReadiness&) = nullptr;
inline void (*afterAlignWatchKeptForTest) (const AlignReadiness&) = nullptr;
inline void (*afterAlignRequestedReadForTest)() = nullptr;
#endif
class AlignReadiness
{
public:
    void newContext() noexcept { started = haveK = false; } // a new session: its first K is still one step from the last
    void forgetClock() noexcept { everK = false; }           // another pair, format or PRE owner: no step leads there
    // A/B: the same candidate starts again under `format` (each start counts the format on). The step
    // of K from its last session to this one is still watched: the host may have taken the delay over.
    void carryInto (std::uint64_t format) const noexcept { carried.store (format); }
    bool carriesInto (std::uint64_t format) const noexcept { return carried.load() == format; }
    void observe (bool enabled, bool playing, bool validK, std::int64_t k, bool disagreement = false) noexcept
    {
        if (disagreement) hearingPending.store (true, std::memory_order_release);
        if (! playing) return;
        // Monitoring uses K even when the listener has disabled automatic correction.
        if (validK) observedK.store (k); // publish the mapping before exposing its new revision
        if (! started || enabled != wasEnabled)
        {
            revision.fetch_add (1);
            started = true;
        }
        wasEnabled = enabled;
        if (validK)
        {
            const bool stepped = everK && k != previousK;
            if (haveK && k != previousK) ++clockMoves;
            if (! haveK || k != previousK)
                revision.fetch_add (1);
            // After the revision: the owner reads the revision again once it has handed an estimate down.
            if (stepped)
            {
                hearingSteps.fetch_add (1, std::memory_order_release);
                const auto amounts = watch.snapshot();
               #ifdef KIRIN_ALIGN_WATCH_TEST
                if (afterAlignWatchReadForTest) afterAlignWatchReadForTest (*this);
               #endif
                const auto agreement = keptAgreement.load();
                if (hostTookOver ({ AlignWatch::frames (amounts.kept) }, previousK, k, agreement)) watch.notify (amounts.kept, watchScope, AlignWatch::takeover);
               #ifdef KIRIN_ALIGN_WATCH_TEST
                if (afterAlignWatchKeptForTest) afterAlignWatchKeptForTest (*this);
               #endif
                if (amounts.next != amounts.kept && hostTookOver ({ AlignWatch::frames (amounts.next) }, previousK, k, agreement)) watch.notify (amounts.next, watchScope, AlignWatch::takeover);
            }
            previousK = k;
            haveK = everK = true; hearingPending.store (false, std::memory_order_release);
        }
        takeoverChecked.store (revision.load(), std::memory_order_release);
    }
    // Keep this pure prediction in step with observe()'s mapping invalidation conditions.
    bool revises (bool enabled, std::int64_t k) const noexcept
    { return ! started || enabled != wasEnabled || ! haveK || k != previousK; }
    void provisionalClockFor (std::uint64_t target) const noexcept
    { provisionalRevision.store (target, std::memory_order_release); }
    void retryClockFor (std::uint64_t target) const noexcept
    { retryRevision.store (target, std::memory_order_release); provisionalRevision.store (0, std::memory_order_release); }
    // A same-revision receipt stays readable; a current answer ends its effect, not an owner clear.
    bool retryClockIs (std::uint64_t target) const noexcept
    { return target != 0 && retryRevision.load (std::memory_order_acquire) == target; }
    bool provisionalClockIs (std::uint64_t target) const noexcept
    { return target != 0 && provisionalRevision.load (std::memory_order_acquire) == target; }
    bool takeoverCheckedFor (std::uint64_t target) const noexcept
    { return takeoverChecked.load (std::memory_order_acquire) == target && ! watch.takeoverInFlight(); }
    std::uint64_t moves() const noexcept { return clockMoves; }
    std::uint64_t hearingPosition() const noexcept { return hearingSteps.load (std::memory_order_acquire); }
    bool hearingProofPending() const noexcept { return hearingPending.load (std::memory_order_acquire); }
    bool movesTo (std::int64_t k) const noexcept { return haveK && k != previousK; }
    std::int64_t clockK() const noexcept { return observedK.load(); }
    // INV-LC28, the owner of PRE's alignment state (non-RT): the kept amount to watch for from now on
    // (0: none). The Audio Thread compares each step of K, from one proven mapping to the next under
    // one pair, format and PRE owner (also from a session's last to the next session's first), with
    // it, there and then: a service slower than the changes still learns that the host took that
    // delay over, whatever K did afterwards. Nothing is logged and nothing waits. watchNext: an
    // estimate about to be kept is watched as well, before the owner reads the revision again, so no
    // step falls between the two; the amount kept so far stays watched throughout.
    void watchNext (std::int64_t frames, std::int64_t agreement, AlignScope scope = {}, std::uint64_t measured = 0) const noexcept
    { keptAgreement.store (agreement); watch.watchNext (frames, scope, measured); }
    void watchKept (std::int64_t frames, std::int64_t agreement, AlignScope scope = {}, std::uint64_t measured = 0) const noexcept
    { keptAgreement.store (agreement); watch.watchKept (frames, scope, measured); }
    void moveKeptScope (AlignScope before, AlignScope after) const noexcept { watch.moveKeptScope (before, after); }
    std::int64_t takenOver (AlignScope scope = {}) const noexcept { return watch.takenOver (scope); }
    bool takeReleased (AlignScope scope) const noexcept { return watch.takeReleased (scope); }
    void setWatchScope (AlignScope scope) noexcept { watchScope = scope; watch.retryProofs(); }
    void releaseWatch() noexcept { watch.release (watchScope, generation()); }
   #ifdef KIRIN_ALIGN_WATCH_TEST
    void watchIdentityNearLimitForTest() noexcept { watch.identityNearLimitForTest(); }
   #endif
    std::uint64_t generation() const noexcept { return revision.load(); }
    bool pending() const noexcept { return confirmed.load() != revision.load(); }
    void recheck() noexcept { if (! pending()) revision.fetch_add (1); }
    void confirm (std::uint64_t measured) noexcept { confirmed.store (measured); }
    void ambiguous (std::uint64_t measured) noexcept { ambiguousRevision.store (measured); }
    bool ambiguous() const noexcept { return pending() && revision.load() != 0 && ambiguousRevision.load() == revision.load(); }
private:
    std::atomic<std::uint64_t> revision { 0 }, confirmed { 0 }, ambiguousRevision { 0 };
    std::atomic<std::uint64_t> takeoverChecked { 0 }, hearingSteps { 0 };
    std::atomic<bool> hearingPending { false };
    mutable std::atomic<std::uint64_t> provisionalRevision { 0 }, retryRevision { 0 };
    std::atomic<std::int64_t> observedK { 0 };
    mutable AlignWatch watch;
    AlignScope watchScope;
    mutable std::atomic<std::int64_t> keptAgreement { 0 };
    mutable std::atomic<std::uint64_t> carried { 0 }; // the format a candidate restart announced
    bool started = false, haveK = false, everK = false, wasEnabled = true; // Audio Thread only
    std::int64_t previousK = 0;
    std::uint64_t clockMoves = 0; // Audio Thread only
};

struct AlignUpdate
{
    bool fading = false; // a new address waits for PRE to fade out
    bool current = false, whole = false; // same-clock request and complete read
    HearingAnswer hearing = HearingAnswer::unverified;
    bool deferred = false; // a short correction PRE's new run does not serve yet: POST until it does
    std::uint64_t revision = 0;
};

// Non-RT publishes requests; only RT owns the applied address and its display.
class RendererAlignment
{
public:
    void request (AlignValue value, AlignContext forContext, std::uint64_t measured = 0, bool resend = false, HearingAnswer hearing = HearingAnswer::checked) noexcept
    { requested.publish (value, forContext, measured, resend, hearing); readiness.confirm (measured); }
    AlignValue requestFor (AlignContext forContext) const noexcept { return requested.read (forContext, {}, readiness.generation()); }
    std::int64_t displayed (AlignContext forContext) const noexcept { return shown.read (forContext).frames; }
    // An address changes only while PRE is silent. One budget spans all holds even across clock
    // moves/seeks: on expiry the service answers and PRE can play at K. BLIND spends the budget
    // against PRE's path for either anonymous source. playedFrames counts playing callbacks.
    AlignUpdate update (AlignPlayback playback, bool blind, bool preSelected, float& weight,
                        std::int64_t readableFrames = std::numeric_limits<std::int64_t>::max(),
                        std::int64_t shortFrames = 0, std::int64_t playedFrames = 0) noexcept
    {
        if (playback.context != context)
        {
            const bool restarted = playback.context.format != context.format && readiness.carriesInto (playback.context.format)
                && AlignContext { context.authority, playback.context.format, context.ownerA, context.ownerB } == playback.context;
            applied = {}; weight = 0.0f; context = playback.context;
            shown.publishDisplay ({}, context);
            newSession();
            if (! restarted) readiness.forgetClock();
        }
        readiness.setWatchScope ({ playback.context, playback.host });
        reach.store (readableFrames, std::memory_order_relaxed); // the service's kept correction
        AlignUpdate result;
        result.revision = readiness.generation();
        fallbackAtRead = readiness.provisionalClockIs (result.revision) ? result.revision : 0;
        if (readiness.retryClockIs (result.revision)) fallbackAtRead = result.revision;
        releasing = reached = provisionalRead = false;
        if (!expired) spentKnown = false;
        else if (!spentKnown) { spentKnown = true; spentMoves = readiness.moves(); }
        const bool moved = expired && spentKnown && !answered && readiness.moves() != spentMoves;
        bool resent = false;
        auto wanted = playback.enabled
            ? requested.read (context, applied, result.revision, &result.current,
                              appliedRevision == result.revision, &resent, blind ? &blindRequest : nullptr, &result.whole, &result.hearing) : AlignValue {};
       #ifdef KIRIN_ALIGN_WATCH_TEST
        if (afterAlignRequestedReadForTest) afterAlignRequestedReadForTest();
       #endif
        const bool refused = resent && result.current
            && (moved || result.revision <= dropped.load (std::memory_order_relaxed));
        if (refused) { wanted = {}; result.current = false; }
        // BLIND: the hold and what it tells follow the requested correction and PRE's path, never the
        // applied address or the selection, which differ between the two anonymous sources.
        if (blind && (!playback.enabled || refused)) blindRequest = {};
        const auto path = blind ? blindRequest : wanted;
        const bool beyond = playback.enabled && wanted.frames > 0 && wanted.frames > readableFrames;
        const bool pathBeyond = playback.enabled && path.frames > 0 && path.frames > readableFrames;
        const bool holdable = playback.enabled && path.frames > 0 && path.frames <= shortFrames;
        blindPath = blind; played = playedFrames; bound = shortFrames; checks = playback.enabled && playback.verify;
        const bool unreached = pathBeyond || readableFrames == std::numeric_limits<std::int64_t>::max();
        // The playing block that calibrates: PRE's reach is not known yet, so nothing says whether a
        // correction's address can be read. Once the budget is spent it plays at K instead of trying.
        // In BLIND no source's own address may decide it: both wait (counted in observed()) until then.
        const bool unknown = playedFrames > 0 && readableFrames == std::numeric_limits<std::int64_t>::max();
        stake = holdable && unreached && (blind || (preSelected && playback.outputAllowed)) && ! expired ? playedFrames : 0;
        if (stake > 0 && held + stake > shortFrames) expired = true; // latched: see served()
        if (expired) stake = 0;
        held += stake; // counted unless this block plays PRE
        result.deferred = (((beyond || pathBeyond) && holdable) || (blind && unknown && path.frames > 0)) && ! expired;
        if (pathBeyond && holdable && expired) { holdEnded = true; unserved.store (true); } // told as unmeasured meanwhile
        const bool atK = unknown && (expired || (blind && path.frames == 0));
        if ((beyond && ! result.deferred) || atK) wanted = {};
        const bool unreadable = applied.frames > 0 && (applied.frames > readableFrames || (blind && atK)); // BLIND may leave it while PRE is silent
        const bool startsSilentPre = playback.firstPreFromPost && result.current && result.whole && !result.deferred && !beyond;
        if (wanted != applied && weight <= 0.0f
            && (! blind || ! preSelected || ! playback.enabled || applied.verifySamples || unreadable || startsSilentPre)) adopt (wanted);
        result.fading = wanted != applied && ! blind;
        if (playback.verify && result.current && appliedRevision != result.revision && weight <= 0.0f)
            adopt (wanted); // only a freshly confirmed clock mapping can move BLIND here
        // A spent budget the service has answered waits for no content check again: at a new clock
        // mapping PRE goes on at K at once (awaits() below) until PRE plays at its address.
        answered = expired && (answered || result.current);
        // A changed revision proposes release; only a clock-proven block may notify its owner.
        releasing = moved && !result.current;
        unconfirmed = readiness.pending() || ! result.current;
        requestCurrent = result.current;
        if (answered && checks && (readiness.pending() || ! result.current) && weight <= 0.0f) adopt ({});
        if (path.frames == 0) unserved.store (false);
        corrected = path.frames > 0;
        // BLIND: a correction is served only where PRE's run is known to reach it (not on the block that calibrates).
        serves = blind ? ! pathBeyond && (path.frames == 0 || readableFrames != std::numeric_limits<std::int64_t>::max())
                       : applied == path;
        return result;
    }
    // A new session or context: its first hold has the whole bound again.
    void newSession() noexcept
    {
        readiness.newContext(); held = stake = 0; expired = holdEnded = false; blindRequest = {}; unserved.store (false);
        spent.store (false); renew();
        reach.store (std::numeric_limits<std::int64_t>::max());
    }
    // This block's proven K, before any PCM read. No publication or generation changes here.
    // A spent answered budget, or a later mapping moving past its unanswered budget, uses K.
    AlignValue resolve (std::int64_t k, float& weight) noexcept
    {
        reached = true;
        if (!checks) return applied;
        const bool revised = readiness.revises (true, k);
        releasing = releasing || (readiness.movesTo (k) && expired && spentKnown && !answered);
        const bool unchecked = readiness.provisionalClockIs (readiness.generation());
        const bool retry = readiness.retryClockIs (readiness.generation());
        provisionalRead = expired && !requestCurrent && unconfirmed && !revised && (unchecked || retry
            || (fallbackAtRead != 0 && fallbackAtRead == readiness.generation()));
        if (provisionalRead && applied != AlignValue {}) { weight = 0.0f; adopt ({}); }
        if ((answered || releasing) && (revised || unconfirmed) && applied != AlignValue {})
        { weight = 0.0f; adopt ({}); }
        return applied;
    }
    std::int64_t servable() const noexcept { return reach.load (std::memory_order_relaxed); } // max until known
    // The hold ended before PRE's run served the correction: PRE plays at K until it does.
    bool unservedCorrection() const noexcept { return unserved.load(); }
    std::uint64_t releasedAt() const noexcept { return dropped.load (std::memory_order_relaxed); } // unanswered clock move
    AlignValue value() const noexcept { return applied; }
    // A clock-proven held block spends the budget. Content waits count after the service saw the
    // budget (arm), once per budget, not per clock mapping. BLIND uses only PRE's path in either
    // assignment. A refused correction address and blind calibration count at once.
    void observed (bool accepted, bool pathClock, const AlignUpdate& update) noexcept
    {
        if (releasing && reached && pathClock)
        { answered = true; readiness.releaseWatch(); dropped.store (readiness.generation(), std::memory_order_relaxed); }
        releasing = false;
        if (accepted) shown.publishDisplay (applied, context);
        const bool path = blindPath ? pathClock : accepted;
        proven.store (path && ! update.deferred, std::memory_order_relaxed);
        const bool waiting = checks && (readiness.pending() || ! update.current || update.revision != readiness.generation());
        const bool refused = ! blindPath && pathClock && ! accepted && applied.frames > 0;
        const bool seen = armed.load (std::memory_order_relaxed) == budget.load (std::memory_order_relaxed);
        if (((path && ((waiting && seen) || update.deferred)) || refused) && stake == 0 && ! expired)
        {
            if (held + played > bound) expired = true; else held += (stake = played);
        }
        else if (blindPath && path && ! waiting && ! update.deferred) served(); // by PRE's path, whatever this source applied
        spent.store (expired, std::memory_order_relaxed);
    }
    bool pathProven() const noexcept { return proven.load (std::memory_order_relaxed); }
    // Proof of the requested address is for hearing credit only; output may continue at the old address.
    bool hearsRequested (const AlignUpdate& update) const noexcept
    { return !checks || (update.hearing == HearingAnswer::checked && hearsRequest (update)); }
    bool hearsBounded (const AlignUpdate& update) const noexcept
    {
        if (!checks || !update.whole || update.revision == 0 || update.revision != readiness.generation() || update.deferred) return false;
        return (update.hearing == HearingAnswer::bounded && hearsRequest (update))
            || (!update.current && provisionalRead && fallbackAtRead == update.revision && applied == AlignValue {});
    }
    bool hearsRequest (const AlignUpdate& update) const noexcept
    { return update.whole && update.current && update.revision == readiness.generation()
        && !readiness.pending() && !update.deferred && applied == blindRequest; }
    // After observed(): a spent budget waits only for an unserved PRE run, not a later content check.
    bool awaits (const AlignUpdate& update) noexcept
    {
        if (! (readiness.pending() || ! update.current || update.revision != readiness.generation())) return update.deferred;
        serves = false;
        return update.deferred || ! ((answered || provisionalRead) && applied == AlignValue {});
    }
    // The content service (non-RT) has seen the present budget waiting for a content check.
    void arm() const noexcept { armed.store (budget.load (std::memory_order_relaxed), std::memory_order_relaxed); }
    // The one budget is spent: a pending content check is answered at once (PRE at K or the kept correction).
    bool budgetSpent() const noexcept { return spent.load (std::memory_order_relaxed); }
    // This block plays PRE at the applied address (or could: in BLIND whichever source is selected,
    // elsewhere with POST selected): it used none of the budget. At its address the budget is whole
    // again; a hold that ended needs PRE's run to serve the correction first.
    void served() noexcept
    {
        held -= stake; stake = 0;
        if (serves && (corrected || ! holdEnded)) { held = 0; expired = holdEnded = false; unserved.store (false); renew(); }
    }
    void confirmApplied (std::uint64_t revision) noexcept { appliedRevision = revision; }
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    bool requestIsResendForTest (AlignContext c) const noexcept
    { bool resend = false; requested.read (c, {}, readiness.generation(), nullptr, false, &resend); return resend; }
   #endif
    AlignReadiness readiness;
private:
    void renew() noexcept { budget.store (budget.load (std::memory_order_relaxed) + 1, std::memory_order_relaxed); } // whole again
    void adopt (AlignValue wanted) noexcept
    {
        if (wanted == applied) return;
        applied = wanted;
        shown.publishDisplay ({}, context); // nothing is claimed until this address is accepted
    }
    AlignRequest requested, shown;
    std::uint64_t appliedRevision = 0, fallbackAtRead = 0; // RT: fallback receipt precedes the request snapshot
    AlignContext context; // Audio Thread only
    AlignValue applied, blindRequest; // Audio Thread only
    // Audio Thread only. held: frames of counted playback without PRE since PRE last played at its
    // address; stake: this block's share of it; expired: the budget is spent (latched); holdEnded: it
    // was spent while PRE's run did not serve a correction; serves: PRE playing this block is PRE at
    // its address (corrected: a correction); answered: the service has answered the spent budget.
    std::int64_t held = 0, stake = 0, played = 0, bound = 0;
    bool expired = false, answered = false, holdEnded = false, serves = false, corrected = false, blindPath = false, checks = false;
    bool spentKnown = false, releasing = false, reached = false, provisionalRead = false;
    std::uint64_t spentMoves = 0;
    std::atomic<std::uint64_t> dropped { 0 }; // last mapping where an unanswered spent budget was released
    bool requestCurrent = false;
    bool unconfirmed = false; // the content check does not cover the mapping read by update()
    std::atomic<bool> unserved { false }, proven { false }, spent { false };
    std::atomic<std::uint64_t> budget { 1 }; // written by the Audio Thread: which budget is running
    mutable std::atomic<std::uint64_t> armed { 0 }; // written by the content service only
    std::atomic<std::int64_t> reach { std::numeric_limits<std::int64_t>::max() };
};
// Settle the address at the point where this block's K is known, never by reading twice.
struct AlignLate
{
    RendererAlignment* alignment = nullptr; float* weight = nullptr;
    AlignValue at (std::int64_t k, AlignValue fixed) const noexcept
    { return alignment != nullptr && weight != nullptr ? alignment->resolve (k, *weight) : fixed; }
};

#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
inline void (*afterAlignFormatChangeForTest)() = nullptr;
#endif
}

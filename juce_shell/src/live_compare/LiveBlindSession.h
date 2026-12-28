#pragma once

#include "LiveCompareRecovery.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <optional>
#include <limits>

#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
class LiveTimingFixtureAccess;
#endif

namespace hypha::live_compare
{
struct BlindCommand
{
    std::uint64_t word = 0;
    std::uint32_t epoch() const noexcept { return static_cast<std::uint32_t> (word >> 32); }
    bool active() const noexcept { return (word & 1) != 0; }
    int stimulus() const noexcept { return (word & 2) != 0 ? 2 : 1; }
    bool firstPre() const noexcept { return (word & 4) != 0; }
    bool pre() const noexcept { return (stimulus() == 1) == firstPre(); }
};

struct BlindAnswerPosition
{
    std::uint64_t host = 0, correction = 0;
    bool hostPending = false; // unresolved proof holds access without discarding the former position
    bool moving = false;
    bool operator== (BlindAnswerPosition that) const noexcept
    { return host == that.host && correction == that.correction && moving == that.moving; }
};
struct BlindView
{
    bool active = false, revealed = false, invalidated = false, firstPre = false;
    int audible = 0, played = 0, selected = 0;
    bool needsRelisten = false, creditCoherent = true;
    BlindAnswerPosition answerPosition;
    bool usedPostFallback = false; // while listening; an accepted answer, then REVEAL, fixes it (told)
    bool fallbackForTiming = false, fallbackForCeiling = false, timingNotRelistened = false; // why, after REVEAL
    std::uint32_t epoch = 0;
    RecoveryReason reason = RecoveryReason::none;
    bool hasCurrentRevealCredit() const noexcept
    { return active && !invalidated && !revealed && played == 3 && creditCoherent && !needsRelisten; }
    bool acceptsGuessAt (BlindAnswerPosition saved) const noexcept
    { return active && !invalidated && creditCoherent && !needsRelisten
            && (answerPosition.moving || answerPosition == saved); }
};

// The command is one atomic word, sampled once per audio block. Receipts retain that exact word.
// Mapping is supplied by the non-RT OS CSPRNG caller. UI never labels a request as actual output.
class BlindSession
{
public:
    // Non-RT only: failed OS randomness must never publish a predictable fallback assignment.
    template <typename RandomBit>
    bool startWith (RandomBit&& randomBit) noexcept
    {
        try { start (randomBit()); return true; }
        catch (...) { end(); return false; }
    }

    void start (bool firstPre) noexcept
    {
        preferenceAnswers = 0; answeredEpoch = 0; publishVotePosition ({}, false); motionSeries.fetch_add (1, std::memory_order_release);
        const auto next = (static_cast<std::uint64_t> (++serial) << 32);
        terminal.store (next, std::memory_order_release);
        request.store (next | 1u | (firstPre ? 4u : 0u), std::memory_order_release);
    }

    void reset() noexcept // a new preparation, or acknowledged END; message thread only
    {
        preferenceAnswers = 0; answeredEpoch = 0; publishVotePosition ({}, false); motionSeries.fetch_add (1, std::memory_order_release);
        const auto next = static_cast<std::uint64_t> (++serial) << 32;
        terminal.store (next, std::memory_order_release);
        request.store (next, std::memory_order_release);
    }

    BlindCommand command() const noexcept { return { request.load (std::memory_order_acquire) }; }
    bool valid (BlindCommand cmd) const noexcept
    {
        const auto state = terminal.load (std::memory_order_acquire);
        return cmd.active() && (state >> 32) == cmd.epoch() && (state & (invalidBit | endedBit)) == 0;
    }

    bool select (int stimulus, BlindAnswerPosition position = {}) noexcept
    {
        auto current = command();
        if (! valid (current) || stimulus < 1 || stimulus > 2) return false;
        // Increment the sequence even when the same source is requested again.
        const auto next = ((current.word + 8u) & ~std::uint64_t (2)) | (stimulus == 2 ? 2u : 0u);
        const int previous = current.stimulus();
        if (!request.compare_exchange_strong (current.word, next, std::memory_order_acq_rel)) return false;
        // A boundary press has exact scope and an anonymous origin. The RT reader may retry
        // if its callback sees the request before the message-thread witness is published.
        pressedCommand.store (0);
        pressedHost.store (position.host); pressedCorrection.store (position.correction);
        pressedFrom.store (previous); pressedMoving.store (movingForTrial());
        pressedCommand.store ((!position.hostPending && (position.correction & 1u) == 0) ? next : 0);
        return true;
    }

    // Audio thread only. Stable output alone does not earn listening credit at the new position.
    void observe (BlindCommand cmd, bool stable, bool creditHearing = true) noexcept
    {
        if (! valid (cmd) || command().word != cmd.word) return;
        if (! stable)
        {
            // A receipt describes the block that is audible now, not merely a source heard
            // earlier in the trial. LOOP revalidation and a same-command crossfade may
            // temporarily return to POST; retaining the old word would make the UI and audit
            // claim that the requested anonymous source still sounds.
            auto heard = cmd.word;
            audible.compare_exchange_strong (heard, 0, std::memory_order_acq_rel);
            return;
        }
        fallbackRun = 0; // the requested source is audible again: a later fallback is counted from zero
        if (creditHearing)
            earn (cmd, 0);
        audible.store (cmd.word, std::memory_order_release);
    }

    // RT only: same eligibility and transition delay for the two anonymous sources.
    // Actual PCM is attested separately from timing. Bounded listening can grant an
    // answer but does not prove a position or remove the re-listening notice.
    void observeAnswer (BlindCommand cmd, bool scoped, bool actual, bool bounded,
                        std::uint64_t generation, std::uint64_t clock, int frames,
                        int transition, int interval, BlindAnswerPosition position = {}, int observedMotionFrames = -1) noexcept
    {
        if (!valid (cmd) || command().word != cmd.word) { answerWarmFrames = answerFrames = 0; return; }
        updateHostMotion (position, observedMotionFrames < 0 ? frames : observedMotionFrames, interval);
        position.moving = movingForTrial();
        if (position.hostPending || !updateAnswerPosition (cmd, position)) return;
        if (relistenStartingSource != 0)
        {
            if (cmd.stimulus() == relistenStartingSource && !oppositePressAt (cmd, position)) return;
            relistenStartingSource = 0;
        }
        if (!scoped || frames <= 0 || !valid (cmd) || command().word != cmd.word)
        { answerWarmFrames = answerFrames = 0; return; }
        if (cmd.word != answerCommand || clock != answerClock || generation != answerGeneration || bounded != answerBounded)
        {
            answerWarmFrames = answerFrames = 0;
            answerCommand = cmd.word; answerClock = clock; answerGeneration = generation; answerBounded = bounded;
        }
        if (answerWarmFrames < transition)
        {
            answerWarmFrames += frames >= transition - answerWarmFrames ? transition - answerWarmFrames : frames;
            return; // discard the same transition block even when POST was already at rest
        }
        if (!actual) { answerFrames = 0; return; }
        if (!bounded) { earn (cmd, position.moving ? unlistenedBit : 0u); return; }
        // The caller already attests actual audio at the new proven K; use the existing bounded interval.
        answerFrames += frames >= interval - answerFrames ? interval - answerFrames : frames;
        if (answerFrames >= interval) earn (cmd, unlistenedBit);
    }

    // The hidden assignment and played receipts survive temporary POST. A fallback is never
    // credited as hearing PRE; the result may disclose it without revealing the current side.
    // Audio Thread only. POST sounded for `frames` of a block that requested PRE. Only a
    // contiguous run of at least `audibleFallbackMs` is disclosed after REVEAL: a shorter,
    // level-matched substitute (one callback at a loop wrap, up to 1024 frames at 44.1/48 kHz or
    // 2048 at 96 kHz, plus the 5 ms return fade) is below the ~25 ms at which a brief change in a
    // continuous signal is heard as its own event, so the listener did not hear "the other
    // source". A stable block of the requested source ends the run; separate short runs never add
    // up to a disclosure. 2048 frames at 48 kHz (43 ms) and any longer run are disclosed.
    void fallback (BlindCommand cmd, int frames, double sampleRate, bool ceiling = false) noexcept
    {
        observe (cmd, false);
        if (! valid (cmd) || ! cmd.pre()) { fallbackRun = 0; return; }
        if (fallbackRunEpoch != cmd.epoch()) { fallbackRunEpoch = cmd.epoch(); fallbackRun = 0; }
        if (fallbackRun == 0) fallbackRunCeiling = fallbackRunTiming = false;
        (ceiling ? fallbackRunCeiling : fallbackRunTiming) = true;
        fallbackRun += static_cast<std::int64_t> (frames > 0 ? frames : 0);
        if (static_cast<double> (fallbackRun) * 1000.0 < audibleFallbackMs * sampleRate) return;
        if (fallbackRunTiming) timingFallbackEpoch.store (cmd.epoch(), std::memory_order_release);
        if (fallbackRunCeiling) ceilingFallbackEpoch.store (cmd.epoch(), std::memory_order_release);
        fallbackEpoch.store (cmd.epoch(), std::memory_order_release);
    }
    static constexpr double audibleFallbackMs = 25.0;

    // Audio Thread or message thread. A concurrent reveal can be invalidated, but a newer trial
    // cannot. Bounded retries handle the single reveal transition, never wait for a UI thread.
    void invalidate (BlindCommand cmd, RecoveryReason reason) noexcept
    {
        auto value = terminal.load (std::memory_order_acquire);
        for (int attempt = 0; attempt < 2 && cmd.active() && (value >> 32) == cmd.epoch()
             && (value & (invalidBit | endedBit)) == 0; ++attempt)
        {
            const auto failed = value | invalidBit | (static_cast<std::uint64_t> (
                reason == RecoveryReason::none ? RecoveryReason::unknown : reason) << 8);
            if (terminal.compare_exchange_strong (value, failed, std::memory_order_acq_rel)) return;
        }
    }

    bool reveal (BlindAnswerPosition position = {}) noexcept
    {
        const auto cmd = command();
        const auto state = view (position);
        if (! valid (cmd) || !state.hasCurrentRevealCredit()) return false;
        auto expected = static_cast<std::uint64_t> (cmd.epoch()) << 32;
        return terminal.compare_exchange_strong (expected, expected | revealedBit | told (cmd.epoch()),
                                                 std::memory_order_acq_rel);
    }

    // Non-RT preference path only. No UI-provided answer count authorises REVEAL.
    // true means PRE (A in candidate comparison), false means POST (B).
    std::optional<bool> acceptPreference (int source, std::uint32_t expectedEpoch, BlindAnswerPosition position = {}) noexcept
    {
        const auto cmd = command(); position.moving = movingForTrial();
        const auto state = view (position);
        if (source < 1 || source > 2 || cmd.epoch() != expectedEpoch || !valid (cmd)
            || state.revealed || state.played != 3 || answeredEpoch == expectedEpoch
            || preferenceAnswers >= 10) return std::nullopt;
        answeredEpoch = expectedEpoch; ++preferenceAnswers; publishVotePosition (position, true);
        // What stands in after the answer changed nothing the listener answered on.
        answeredTold.store ((static_cast<std::uint64_t> (cmd.epoch()) << 32) | disclosure (cmd.epoch()),
                            std::memory_order_release);
        return (source == 1) == cmd.firstPre();
    }
    enum class NextPreference { started, notReady, randomUnavailable };
    template <typename RandomBit>
    NextPreference nextPreferenceWith (std::uint32_t expectedEpoch, RandomBit&& randomBit) noexcept
    {
        const auto cmd = command();
        if (cmd.epoch() != expectedEpoch || !valid (cmd) || view().revealed
            || answeredEpoch != expectedEpoch || preferenceAnswers == 0 || preferenceAnswers >= 10)
            return NextPreference::notReady;
        bool firstPre = false;
        try { firstPre = randomBit(); }
        catch (...) { end(); return NextPreference::randomUnavailable; }
        if (!valid (cmd) || command().word != cmd.word || view().revealed) return NextPreference::notReady;
        if (serial == std::numeric_limits<std::uint32_t>::max())
        { end(); return NextPreference::randomUnavailable; }
        const auto next = static_cast<std::uint64_t> (++serial) << 32;
        terminal.store (next, std::memory_order_release);
        // Same anonymous source number, independent new assignment. Old played/
        // audible receipts are rejected by epoch; no RT-owned field is written.
        request.store (next | 1u | (cmd.stimulus() == 2 ? 2u : 0u) | (firstPre ? 4u : 0u),
                       std::memory_order_release);
        return NextPreference::started;
    }
    bool revealPreference (std::uint32_t expectedEpoch, BlindAnswerPosition position = {}) noexcept
    {
        const auto cmd = command();
        const auto round = view (position);
        if (!valid (cmd) || cmd.epoch() != expectedEpoch || preferenceAnswers == 0
            || !round.hasCurrentRevealCredit()) return false;
        auto expected = static_cast<std::uint64_t> (cmd.epoch()) << 32;
        return terminal.compare_exchange_strong (expected, expected | revealedBit | told (cmd.epoch()),
                                                 std::memory_order_acq_rel);
    }

    void end() noexcept
    {
        preferenceAnswers = 0; answeredEpoch = 0; publishVotePosition ({}, false); motionSeries.fetch_add (1, std::memory_order_release);
        const auto cmd = command();
        auto value = terminal.load (std::memory_order_acquire);
        for (int attempt = 0; attempt < 2 && (value >> 32) == cmd.epoch(); ++attempt)
            if (terminal.compare_exchange_strong (value, value | endedBit, std::memory_order_acq_rel)) break;
        request.store (cmd.word & ~std::uint64_t (1), std::memory_order_release);
    }

    BlindView view() const noexcept
    {
        const auto cmd = command();
        const auto state = terminal.load (std::memory_order_acquire);
        const auto heard = played.load (std::memory_order_acquire);
        BlindView result;
        result.epoch = cmd.epoch();
        result.selected = valid (cmd) ? cmd.stimulus() : 0;
        // REVEAL put the trial's own facts into its word: a later stop, seek or choice adds nothing to RESULT.
        const bool fixedAtReveal = (state >> 32) == cmd.epoch() && (state & revealedBit) != 0;
        const auto facts = fixedAtReveal ? state : told (cmd.epoch());
        result.usedPostFallback = (facts & usedBit) != 0;
        result.fallbackForTiming = (facts & timingBit) != 0;
        result.fallbackForCeiling = (facts & ceilingBit) != 0;
        result.timingNotRelistened = (facts & unlistenedBit) != 0;
        result.reason = (state >> 32) == cmd.epoch()
            ? static_cast<RecoveryReason> ((state >> 8) & 0xffu) : RecoveryReason::none;
        result.active = cmd.active();
        result.invalidated = cmd.active() && ! valid (cmd);
        result.revealed = cmd.active() && ! result.invalidated && (state & revealedBit) != 0;
        result.firstPre = result.revealed && cmd.firstPre();
        result.played = valid (cmd) && (heard >> 32) == cmd.epoch() ? static_cast<int> (heard & 3u) : 0;
        result.audible = valid (cmd) && audible.load (std::memory_order_acquire) == cmd.word ? cmd.stimulus() : 0;
        return result;
    }

    BlindView view (BlindAnswerPosition position) const noexcept
    {
        auto result = view();
        if (result.revealed) return result; // disclosed history does not change
        position.moving = movingForTrial();
        result.answerPosition = position;
        const bool positionPending = position.hostPending && !position.moving;
        const auto before = playedSequence.load (std::memory_order_acquire);
        const auto word = played.load (std::memory_order_relaxed);
        const BlindAnswerPosition heard { playedHost.load (std::memory_order_relaxed),
                                         playedCorrection.load (std::memory_order_relaxed), false,
                                         playedMoving.load (std::memory_order_relaxed) };
        std::atomic_thread_fence (std::memory_order_acquire);
        const bool stable = (before & 1u) == 0 && before == playedSequence.load (std::memory_order_acquire);
        const bool sameTrial = result.active && !result.invalidated && (word >> 32) == result.epoch;
        const bool exact = stable && sameTrial && !positionPending && heard == position && (position.correction & 1u) == 0;
        result.played = exact ? static_cast<int> (word & 3u) : 0;
        const auto vote = readVotePosition();
        result.creditCoherent = stable && vote.coherent && !positionPending;
        if (!result.creditCoherent) result.played = 0;
        result.needsRelisten = result.creditCoherent && result.active && !result.invalidated && result.played != 3
            && (vote.changed (position) || (sameTrial && ((word & relistenBit) != 0 || (!exact && (word & 3u) != 0))));
        return result;
    }

private:
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    friend class ::LiveTimingFixtureAccess; // synchronous test-only observation of the Audio receipt
   #endif
    static constexpr std::uint64_t revealedBit = 1u;
    static constexpr std::uint64_t invalidBit = 8u;
    static constexpr std::uint64_t endedBit = 16u;
    // Above the reason's byte: which POST stood in, and why, as of REVEAL (or of the accepted answer).
    static constexpr std::uint64_t usedBit = 1u << 16, timingBit = 1u << 17, ceilingBit = 1u << 18;
    static constexpr std::uint64_t unlistenedBit = 1u << 19, toldBits = usedBit | timingBit | ceilingBit | unlistenedBit;
    static constexpr std::uint64_t relistenBit = 1u << 20;
    bool movingForTrial() const noexcept
    {
        const auto owner = motionSeries.load (std::memory_order_acquire) << 1;
        return motionReceipt.load (std::memory_order_acquire) == (owner | 1u)
            && owner == (motionSeries.load (std::memory_order_acquire) << 1);
    }
    // Two proved steps, even if too rapid to hear either anew, show a moving clock.
    // Only observed playing frames age this evidence. A new vote gets a new anonymous
    // draw, not a new timing history; END and a new trial still end the motion series.
    void updateHostMotion (BlindAnswerPosition p, int frames, int interval) noexcept
    {
        const auto owner = motionSeries.load (std::memory_order_acquire) << 1;
        const auto limit = std::max<std::int64_t> (1, 3LL * interval);
        if (motionOwner != owner)
        {
            motionOwner = owner; motionHost = p.host; motionAge = limit + 1; haveMotionStep = false; parkedMotionCredits = 0;
            motionSpaced = endedRapid = false;
            motionReceipt.store (owner, std::memory_order_release);
        }
        motionAge = std::min (limit + 1, motionAge + std::max (0, frames));
        if (!p.hostPending && p.host != motionHost)
        {
            const bool recurring = haveMotionStep && motionAge <= limit;
            if (recurring && motionAge >= interval) motionSpaced = true; // a step far enough apart to be heard anew
            endedRapid = false;
            motionReceipt.store (owner | static_cast<std::uint64_t> (recurring), std::memory_order_release);
            motionHost = p.host; motionAge = 0; haveMotionStep = true;
        }
        else if (motionAge > limit && haveMotionStep)
        {
            endedRapid = !motionSpaced; motionSpaced = false; // only steps too rapid to hear anew
            haveMotionStep = false; parkedMotionCredits = 0;
            motionReceipt.store (owner, std::memory_order_release);
        }
    }
    struct VotePosition
    {
        BlindAnswerPosition position;
        bool present, coherent;
        bool changed (BlindAnswerPosition current) const noexcept { return present && !(position == current); }
    };
    // The accepted vote is message-thread-owned; audio consults only this bounded snapshot.
    void publishVotePosition (BlindAnswerPosition position, bool present) noexcept
    {
        voteSequence.fetch_add (1, std::memory_order_acq_rel);
        voteHost.store (position.host, std::memory_order_relaxed);
        voteCorrection.store (position.correction, std::memory_order_relaxed);
        votePresent.store (present, std::memory_order_relaxed); voteMoving.store (position.moving, std::memory_order_relaxed);
        voteSequence.fetch_add (1, std::memory_order_release);
    }
    VotePosition readVotePosition() const noexcept
    {
        const auto before = voteSequence.load (std::memory_order_acquire);
        VotePosition result { { voteHost.load (std::memory_order_relaxed),
                                voteCorrection.load (std::memory_order_relaxed), false,
                                voteMoving.load (std::memory_order_relaxed) },
                              votePresent.load (std::memory_order_relaxed), false };
        std::atomic_thread_fence (std::memory_order_acquire);
        result.coherent = (before & 1u) == 0 && before == voteSequence.load (std::memory_order_acquire);
        return result;
    }
    bool oppositePressAt (BlindCommand cmd, BlindAnswerPosition position) const noexcept
    {
        return !position.hostPending && pressedCommand.load() == cmd.word
            && pressedHost.load() == position.host && pressedCorrection.load() == position.correction
            && pressedFrom.load() != cmd.stimulus() && pressedMoving.load() == position.moving
            && pressedCommand.load() == cmd.word;
    }
    void publishCredit (std::uint64_t word) noexcept
    {
        playedSequence.fetch_add (1, std::memory_order_acq_rel);
        playedHost.store (answerPosition.host, std::memory_order_relaxed);
        playedCorrection.store (answerPosition.correction, std::memory_order_relaxed);
        playedMoving.store (answerPosition.moving, std::memory_order_relaxed);
        played.store (word, std::memory_order_relaxed);
        playedSequence.fetch_add (1, std::memory_order_release);
    }
    bool updateAnswerPosition (BlindCommand cmd, BlindAnswerPosition position) noexcept
    {
        if (answerEpoch == cmd.epoch() && answerPosition == position) return true;
        const auto vote = readVotePosition();
        if (!vote.coherent) return false;
        const auto old = played.load (std::memory_order_relaxed);
        const bool sameTrial = answerEpoch == cmd.epoch() && (old >> 32) == cmd.epoch();
        const bool departedMotion = sameTrial && answerPosition.moving && !position.moving;
        // Rapid-only motion ended and K never stepped after both sources actually sounded at it:
        // those two receipts are of this very position. Restored or older bits are not kept.
        const bool heardBothHere = departedMotion && endedRapid && answerPosition.host == position.host
            && answerPosition.correction == position.correction && (old & heardHere & 3u) == 3u && !vote.changed (position);
        const bool settlingSameHost = sameTrial && relistening && !departedMotion && answerPosition.host == position.host
            && answerPosition.correction != position.correction && (old & 3u) == 0;
        if (!sameTrial || departedMotion) parkedMotionCredits = 0;
        else if (!answerPosition.moving && answerPosition.host != position.host && (old & relistenBit) == 0)
            parkedMotionCredits = old & (3u | unlistenedBit);
        const auto movingCredits = sameTrial && position.moving ? (old | parkedMotionCredits) & (3u | unlistenedBit) : 0u;
        relistening = !position.moving && !heardBothHere && (departedMotion || vote.changed (position)
            || (sameTrial && (old & (3u | relistenBit)) != 0));
        if (!settlingSameHost || position.moving)
            relistenStartingSource = relistening && !oppositePressAt (cmd, position) ? cmd.stimulus() : 0;
        answerEpoch = cmd.epoch(); answerPosition = position;
        answerWarmFrames = answerFrames = 0; heardHere = 0;
        publishCredit ((static_cast<std::uint64_t> (cmd.epoch()) << 32)
            | movingCredits | (movingCredits ? unlistenedBit : 0u)
            | (heardBothHere ? old & (3u | unlistenedBit) : 0u) | (relistening ? relistenBit : 0));
        return true;
    }
    void earn (BlindCommand cmd, std::uint64_t mark) noexcept
    {
        heardHere |= cmd.stimulus() == 1 ? 1u : 2u; // actually earned at the current answer position
        const auto prior = played.load (std::memory_order_relaxed);
        const auto mask = (prior >> 32) == cmd.epoch() ? (prior & (3u | unlistenedBit | relistenBit)) : 0u;
        const auto next = (static_cast<std::uint64_t> (cmd.epoch()) << 32) | mask | (cmd.stimulus() == 1 ? 1u : 2u) | mark;
        if (prior != next) publishCredit (next);
    }
    // The audio thread stores the causes before the fact, so a read fact always has its causes.
    std::uint64_t disclosure (std::uint32_t epoch) const noexcept
    {
        const auto heard = played.load (std::memory_order_acquire);
        const auto bounded = (heard >> 32) == epoch ? (heard & unlistenedBit) : 0u;
        if (fallbackEpoch.load (std::memory_order_acquire) != epoch) return bounded;
        return bounded | usedBit | (timingFallbackEpoch.load (std::memory_order_acquire) == epoch ? timingBit : 0)
            | (ceilingFallbackEpoch.load (std::memory_order_acquire) == epoch ? ceilingBit : 0);
    }
    // An answered round keeps what had stood in by its answer; any other round, what has until now.
    std::uint64_t told (std::uint32_t epoch) const noexcept
    {
        const auto answered = answeredTold.load (std::memory_order_acquire);
        return answered != 0 && (answered >> 32) == epoch ? answered & toldBits : disclosure (epoch);
    }
    std::atomic<std::uint32_t> fallbackEpoch { 0 }, timingFallbackEpoch { 0 }, ceilingFallbackEpoch { 0 };
    std::uint64_t answerCommand = 0, answerClock = 0, answerGeneration = 0;
    int answerWarmFrames = 0, answerFrames = 0; // Audio Thread only, saturating.
    bool answerBounded = false, relistening = false;
    std::uint32_t answerEpoch = 0;
    BlindAnswerPosition answerPosition {}; // Audio Thread only
    int relistenStartingSource = 0;
    std::atomic<std::uint64_t> pressedCommand { 0 }, pressedHost { 0 }, pressedCorrection { 0 };
    std::atomic<int> pressedFrom { 0 };
    std::atomic<std::uint64_t> playedSequence { 0 }, playedHost { 0 }, playedCorrection { 0 };
    std::int64_t fallbackRun = 0; // audio thread only: contiguous POST frames while PRE was requested
    std::uint32_t fallbackRunEpoch = 0; // audio thread only
    bool fallbackRunTiming = false, fallbackRunCeiling = false; // audio thread only: what filled this run
    unsigned preferenceAnswers = 0; // message thread only; never persisted
    std::uint32_t answeredEpoch = 0; // one accepted answer per round
    std::uint32_t serial = 0; // message thread only
    std::atomic<std::uint64_t> request { 0 }, terminal { 0 }, played { 0 }, audible { 0 };
    std::atomic<std::uint64_t> answeredTold { 0 }; // written by the message thread only
    std::atomic<std::uint64_t> voteSequence { 0 }, voteHost { 0 }, voteCorrection { 0 };
    std::atomic<bool> votePresent { false }, voteMoving { false }, playedMoving { false }, pressedMoving { false };
    std::atomic<std::uint64_t> motionReceipt { 0 }, motionSeries { 1 };
    std::uint64_t motionHost = 0, motionOwner = 0, parkedMotionCredits = 0, heardHere = 0; // Audio Thread only
    std::int64_t motionAge = 0;
    bool haveMotionStep = false, motionSpaced = false, endedRapid = false;
};
static_assert (std::atomic<std::uint64_t>::is_always_lock_free, "Blind receipts must be lock-free");
}

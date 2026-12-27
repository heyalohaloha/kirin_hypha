#pragma once
#include "HyphaComparisonNotices.h"

// A LISTEN, BLIND or A/B press that waits says what it waits for, all the time it waits (2026-11-11):
// POST returning to its normal level, the A/B tail clearing from B, or the DAW to play again.
namespace hypha::live_compare_ui
{
enum class QueuedStart { listen, blind, candidate };

// A realtime bounce cannot be told from playback (only an offline render is reported), so it records what
// the comparison plays. The first LISTEN, BLIND or A/B that starts in a plug-in says so once; the buttons'
// help says it too.
inline constexpr const char* realtimeBounceNotice = comparison_ui::beforeRealtimeBounce;
enum class QueuedWait { returning, tail, stopped, other };
// The host's bypass holds POST's return past the press's 10 s: the press ends; the return finishes once
// bypass is off (INV-LC14).
inline constexpr const char* bypassHoldsReturnNotice = "Bypass is on: turn it off, then press again";
inline constexpr const char* offlineHoldsReturnNotice = "Offline export: wait for POST to return, then press again";

// What the press waits for now. Stopped comes first; the bounded return can also finish without playback.
constexpr QueuedWait queuedWait (bool playing, bool returning, bool tailClearing) noexcept
{
    return ! playing ? QueuedWait::stopped
         : returning ? QueuedWait::returning
         : tailClearing ? QueuedWait::tail : QueuedWait::other;
}

// Reference selections resume after the A/B tail clears.
enum class AfterTail : unsigned char { none, referenceV, referenceC, referenceB };
constexpr const char* afterTailNotice (AfterTail action, bool playing) noexcept
{
    switch (action)
    {
        case AfterTail::referenceV: return playing ? "Clearing the A/B tail, then V" : "Waiting up to 10 s, then V";
        case AfterTail::referenceC: return playing ? "Clearing the A/B tail, then C" : "Waiting up to 10 s, then C";
        case AfterTail::referenceB: return playing ? "Clearing the A/B tail, then B" : "Waiting up to 10 s, then B";
        case AfterTail::none:       break;
    }
    return "";
}

// POST's return after A/B, and the tail's proof that ordinary audio passed through B, cannot move while
// the host bypasses the plug-in or renders offline.
enum class ReturnBlock : unsigned char { none, bypass, offline };
template <class Processor> ReturnBlock returnBlock (Processor& processor, bool tailPending = false)
{
    if (! (tailPending || processor.candidateReturning() || processor.liveCompareStatus().finishing))
        return ReturnBlock::none;
    if (processor.isNonRealtime()) return ReturnBlock::offline;
    // A host that switches the insert off by deactivating it (Cakewalk, Studio One) stops calling it
    // without touching the bypass parameter: that is a bypass too.
    if (! processor.hostComponentIsActive()) return ReturnBlock::bypass;
    const auto* bypass = processor.getBypassParameter();
    return bypass != nullptr && bypass->getValue() >= 0.5f ? ReturnBlock::bypass : ReturnBlock::none;
}

template <class Processor> const char* afterTailWaitNotice (AfterTail action, Processor& processor)
{
    return afterTailNotice (action, processor.isPlaying());
}
// A POST whose own tail cannot clear because the host bypasses it or renders offline says so in its own
// window, even when no press waits there.
inline constexpr const char* tailBypassNotice = "Bypass is on: the A/B tail clears after it is off";
inline constexpr const char* tailOfflineNotice = "Offline export: A/B return is still pending";
template <class Processor> const char* heldTailNotice (Processor& processor)
{
    if (! processor.candidateTailPending()) return "";
    const auto block = returnBlock (processor, true);
    return block == ReturnBlock::offline ? tailOfflineNotice : block == ReturnBlock::bypass ? tailBypassNotice : "";
}

constexpr const char* queuedStartNotice (QueuedStart start, QueuedWait wait) noexcept
{
    switch (wait)
    {
        case QueuedWait::returning:
            return start == QueuedStart::blind ? "Returning POST to normal, then BLIND"
                 : start == QueuedStart::candidate ? "Returning POST to normal, then A/B"
                 : "Returning POST to normal, then LISTEN";
        case QueuedWait::tail:
            return start == QueuedStart::blind ? "Clearing the A/B tail, then BLIND"
                 : start == QueuedStart::candidate ? "Clearing the A/B tail, then A/B"
                 : "Clearing the A/B tail, then LISTEN";
        case QueuedWait::stopped:
            return start == QueuedStart::blind ? "Waiting up to 10 s, then BLIND"
                 : start == QueuedStart::candidate ? "Waiting up to 10 s, then A/B"
                 : "Waiting up to 10 s, then LISTEN";
        case QueuedWait::other:
            break;
    }
    return start == QueuedStart::blind ? "Waiting to start BLIND"
         : start == QueuedStart::candidate ? "Waiting to start A/B"
         : "Waiting to start LISTEN";
}
}

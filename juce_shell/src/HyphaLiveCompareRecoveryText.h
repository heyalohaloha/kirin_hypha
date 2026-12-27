#pragma once
#include "HyphaHostAvailability.h"
#include "HyphaPreProcessingNotice.h"

#include "live_compare/LiveCompareProcessorState.h"

namespace hypha::live_compare_ui
{
using Reason = live_compare::RecoveryReason;
const char* startFailure (live_compare::StartResult result) noexcept;

inline bool startNeedsPreChoice (live_compare::StartResult result) noexcept
{ return result == live_compare::StartResult::noPair || result == live_compare::StartResult::preUnavailable; }
inline const char* preUnavailableNotice() noexcept { return "PRE not running; choose again"; }
// The host changed the audio format during the press: the same PRE, so no re-pick, only the press again.
inline constexpr const char* formatChangedStartNotice = "Audio format changed. Press LISTEN again.";
// The two MATCH span refusals take different recovery actions; keep both in the full-text ledger.
inline constexpr const char* matchSpanTooShortNotice = "No MATCH: play at least 3 seconds";
inline constexpr const char* matchSpanLostNotice = "ALL PLAYED lost audio. END and restart.";

inline const char* cause (Reason reason) noexcept
{
    switch (reason)
    {
        case Reason::stopped: return "DAW playback stopped";
        case Reason::positionChanged: return "DAW position was discontinuous";
        case Reason::callbackGap: return "Audio callback gap detected";
        case Reason::projectClockMissing: return "DAW position unavailable";
        case Reason::clockMissing: return "Audio clock unavailable";
        case Reason::preLate: return "PRE arrives after POST";
        case Reason::contentAmbiguous: return "Audio timing is ambiguous";
        case Reason::calibrating: return "PRE timing is not confirmed";
        case Reason::loopUnproven: return "The PRE loop occurrence is not verified";
        case Reason::loopWaiting: return "Loop boundary timing is not confirmed";
        case Reason::loopTooShort: return "The loop is shorter than the verified timing range";
        case Reason::loopClockUnavailable: return "DAW timing cannot identify this loop occurrence";
        case Reason::reaperFirstCycle: return "Checking the loop timing; POST plays";
        case Reason::reaperDelayUnverified: return "Loop delay is not verified; POST plays";
        case Reason::reaperLoopTooShort: return "The loop is shorter than the verified timing range";
        case Reason::cycleUnverified: return "PRE/POST timing is unverified during Cycle.";
        case Reason::writing: return "PRE data is being written";
        case Reason::beforeRun: return "PRE continuity changed";
        case Reason::notWritten: return "PRE data has not arrived";
        case Reason::overwritten: return "PRE data is no longer buffered";
        case Reason::torn: return "PRE data changed during reading";
        case Reason::foreignRing: return "PRE identity or format changed";
        case Reason::pairChanged: return "The selected PRE changed";
        case Reason::preUnavailable: return "PRE connection was lost";
        case Reason::formatChanged: return "Audio format changed";
        case Reason::restored: return "Plugin state was restored";
        case Reason::compensationOff: return "DAW delay compensation is off";
        case Reason::contentChanged: return "Audio timing changed";
        case Reason::bypassed: return "Plugin bypass was reported";
        case Reason::offline: return "Offline rendering was reported";
        case Reason::outputTaken: return "Another audition took the output";
        case Reason::gainChanged: return "The fixed MATCH became invalid";
        case Reason::nonFinite: return "Invalid audio samples detected";
        case Reason::ceiling: return "The approved level limit was exceeded";
        case Reason::blockTooLarge: return "Audio block exceeded prepared size";
        case Reason::randomUnavailable: return "Random assignment was unavailable";
        case Reason::none: case Reason::unknown: return "Comparison could not be verified";
    }
    return "Comparison could not be verified";
}

enum class RecoveryAction { none, automatic, play, stopPlay, compensation, checkPre,
                            checkLevels, selectPre, endBlind, returnLevel, listen, loopOff,
                            noOutputLatency, cycleOff, cycleOffEndBlind, busy };

// After the cause: what plays now and how to go on. The short status in the footer is the same
// story cut to fit; the help line and the status window tell it whole as "LISTEN: <cause>. <next step>"
// (PluginEditorHelpLine.cpp).
inline const char* nextStep (RecoveryAction action) noexcept
{
    switch (action)
    {
        case RecoveryAction::automatic: return "POST plays until PRE is confirmed, then it resumes by itself.";
        case RecoveryAction::play: return "POST plays now. Play the DAW to resume.";
        case RecoveryAction::stopPlay: return "POST plays now. Stop and play the DAW to continue.";
        case RecoveryAction::compensation: return "POST plays now. Turn on the DAW's delay compensation.";
        case RecoveryAction::checkPre: return "POST plays now. Check the PRE in PAIR, then MENU > LISTEN.";
        case RecoveryAction::checkLevels: return "POST plays now. Check chain levels; PRE resumes when safe.";
        case RecoveryAction::selectPre: return "POST plays now. Select PRE to compare again.";
        case RecoveryAction::endBlind: return "Press END, then start BLIND again.";
        case RecoveryAction::returnLevel: return "POST is still lowered. Press RETURN, then LISTEN.";
        case RecoveryAction::listen: return "POST plays now. MENU > LISTEN compares again.";
        case RecoveryAction::loopOff: return "POST plays now. Turn off the DAW's Loop Playback to compare.";
        case RecoveryAction::cycleOff: return "Restart playback once to compare (POST)";
        case RecoveryAction::cycleOffEndBlind: return "Restart playback once. Press END, then start BLIND again.";
        case RecoveryAction::noOutputLatency: return "POST plays now. PRE timing cannot be verified from this DAW's audio clock.";
        case RecoveryAction::busy: case RecoveryAction::none: break;
    }
    return "";
}
struct RecoveryPresentation
{
    Reason reason = Reason::none; // history, independent of the current remedy
    RecoveryAction action = RecoveryAction::none;
    const char* instruction = "";
};

// One message for both named and anonymous listening. A first pass is an observation,
// whereas an unavailable host API cannot be repaired by extending the loop.
inline RecoveryPresentation loopRecovery (Reason reason, live_compare::ReaperChainRestriction restriction) noexcept
{
    if (reason == Reason::reaperFirstCycle || reason == Reason::reaperDelayUnverified)
    {
        if (const auto* text = live_compare::reaperRestrictionText (restriction); *text)
            return { reason, RecoveryAction::none, text };
        if (reason == Reason::reaperDelayUnverified)
            return { reason, RecoveryAction::loopOff, "Loop timing unavailable; turn loop off to compare (POST)" };
    }
    if (reason == Reason::loopWaiting || reason == Reason::reaperFirstCycle)
        return { reason, RecoveryAction::automatic, "Waiting for the first loop pass (POST)" };
    if (reason == Reason::reaperLoopTooShort || reason == Reason::loopTooShort)
        return { reason, RecoveryAction::none, "Use a longer loop; POST plays" };
    if (reason == Reason::loopClockUnavailable)
        return { reason, RecoveryAction::loopOff, "Loop timing unavailable; turn loop off to compare (POST)" };
    if (reason == Reason::loopUnproven)
        return { reason, RecoveryAction::automatic, "Timing unavailable; check PRE and play (POST)" };
    return {};
}

// INV-LC10: a strong estimate the clock cannot act on. PRE (A) still sounds at K, so the notice
// names no output and, in BLIND, does not depend on the source selected.
inline const char* chainDelayNotice() noexcept { return "Check delay compensation"; }
// INV-LC28: the bounded wait ended without a confirmed position; PRE (A) plays at K. Never the source.
// Shown as "<this> / <chainDelayNotice()>", short enough for the 300% footer.
inline const char* unmeasuredNotice() noexcept { return "Delay unmeasured"; }
// INV-LC28: the bound ended unconfirmed; PRE (A) plays at K plus the correction confirmed before.
inline const char* notRemeasuredNotice() noexcept { return "Delay not re-measured"; }
// BLIND, INV-LC28: a delay settled during the trial; PRE's read position follows while the listener
// is away from PRE, so the same words show for both sources until each has been heard.
inline const char* unappliedNotice() noexcept { return "Delay changed: hear both sources"; }
inline Reason contentNoticeReason (std::int64_t lagFrames) noexcept
{ return lagFrames > 0 ? Reason::preLate : Reason::contentChanged; }
inline const char* positionNotice (bool candidate) noexcept
{ return candidate ? "Position unconfirmed; B plays" : "Position unconfirmed; POST plays"; }
inline const char* candidateUnconfirmedNotice() noexcept { return "Position unconfirmed; A plays"; }
inline constexpr const char* positionUnknown = "Position unconfirmed";
struct CandidatePosition
{
    const char* text;
    bool lightA;
};
// An inconclusive alignment estimate says nothing about the monitor side. Use the
// renderer's report, not the requested switch. On an ambiguous handover keep the
// requested light, but never announce the requested source as the one being heard.
inline CandidatePosition candidatePosition (const live_compare::Status& state, bool liveOutput) noexcept
{
    const bool fallback = state.preSelected && state.preWaiting && !state.preAudible;
    if (!liveOutput || !state.active || state.finishing || state.interrupted || state.timingReentryPending
        || state.verdict != live_compare::Verdict::accepted
        || (!fallback && (state.preWaiting || state.preSelected != state.preAudible)))
        return { positionUnknown, state.preSelected };
    return { state.preAudible ? candidateUnconfirmedNotice() : positionNotice (true), state.preAudible };
}

inline const char* candidateRecoveryText (bool hostInactive, bool bypassed) noexcept
{
    return hostInactive ? "A/B: enable PRE2 in the DAW"
        : bypassed ? "A/B: enable PRE2; bypass is on"
                   : "A/B: timing unavailable; check PRE1 and PRE2";
}

inline RecoveryPresentation blindRecovery (const live_compare::LiveBlindStatus& state, bool stopped,
                                          bool resultPlaybackStopped = false) noexcept
{
    const auto reason = state.reason == Reason::none ? state.observation : state.reason;
    if (!stopped && state.prolongedWait && (resultPlaybackStopped || reason == Reason::stopped))
        return { Reason::stopped, RecoveryAction::play, "DAW stopped. Play; check output." };
    if (!stopped && state.prolongedWait && state.candidate
        && (state.candidateHostInactive || state.candidateBypassed))
        return { reason, RecoveryAction::checkPre, candidateRecoveryText (state.candidateHostInactive, state.candidateBypassed) };
    if (!stopped && state.signalWait)
        return { Reason::none, RecoveryAction::none, "MATCH waits for more signal" };
    if (!stopped && !state.prolongedWait) return {};
    if (!stopped && (reason == Reason::ceiling || reason == Reason::nonFinite))
        return { reason, RecoveryAction::checkLevels, "Check chain levels; resumes automatically (POST)" };
    // The named view can identify B/POST; the blind trial must not identify
    // the sounding source while the read position is unconfirmed.
    if (!stopped && state.observation == Reason::contentAmbiguous)
        return { Reason::contentAmbiguous, RecoveryAction::none, positionUnknown };
    // An uncertified AAX host looping a range observes an unidentifiable loop too; loop playback off
    // restores the linear proof, so this actionable remedy comes before the host boundaries below.
    if (reason == Reason::cycleUnverified || (! stopped && live_compare::isAuCycle (state.loopBlock)))
        return { Reason::cycleUnverified, stopped ? RecoveryAction::cycleOffEndBlind : RecoveryAction::cycleOff,
                 stopped ? "Restart playback once. Press END, then start BLIND again."
                         : state.loopBlock == live_compare::LoopPairingBlock::auCycleShort
                             ? "Cycle under 0.25 s: use a longer range to compare" : "Restart playback once to compare" };
    if (state.loopBlock == live_compare::LoopPairingBlock::aaxLoop && ! stopped)
        return { reason, RecoveryAction::loopOff, "Turn off Loop Playback to compare" };
    if (!stopped && state.observation == Reason::loopClockUnavailable)
        return { reason, RecoveryAction::loopOff, "Turn off Loop Playback to compare" };
    if (!stopped)
        if (const auto loop = loopRecovery (state.observation, state.reaperRestriction); *loop.instruction)
            return loop;
    if (state.timingUnavailable)
        return { reason, RecoveryAction::none, "Timing unavailable; check PRE and play (POST)" };
    // A host that never reports a clock or its output latency: no stop/play or retry would help.
    if (state.clockUnavailable)
        return { reason, RecoveryAction::noOutputLatency, "This DAW has no verified audio clock; PRE is unavailable" };
    if (state.compensationOff)
        return { reason, RecoveryAction::compensation, stopped ? "Enable compensation; END, then BLIND"
                                                              : "Enable DAW delay compensation" };
    if (state.observation == Reason::loopTooShort
        || state.observation == Reason::loopClockUnavailable)
        return { reason, RecoveryAction::none, "Timing unavailable; check PRE and play (POST)" };
    if (! stopped && state.contentHeld)
        return { contentNoticeReason (state.contentLagFrames), RecoveryAction::none, chainDelayNotice() };
    if (! stopped)
    {
        if (state.candidate) return { reason, RecoveryAction::checkPre, candidateRecoveryText (false, false) };
        if (reason == Reason::notWritten) return { reason, RecoveryAction::automatic, "Keep playing; resumes when confirmed" };
        return { reason, RecoveryAction::automatic, "Keep playing; resumes when confirmed" };
    }
    if (reason == Reason::pairChanged || reason == Reason::preUnavailable || reason == Reason::foreignRing)
        return { reason, RecoveryAction::checkPre, "Check the PRE pair; END, then BLIND" };
    if (reason == Reason::nonFinite || reason == Reason::ceiling)
        return { reason, RecoveryAction::checkLevels, "Check chain levels; END, then BLIND" };
    if (reason == Reason::bypassed) return { reason, RecoveryAction::endBlind, "Disable bypass; END, then BLIND" };
    return { reason, RecoveryAction::endBlind, "END, then start BLIND again" };
}

// Pure projection: retained history never dictates whether a button currently exists. Current
// blockers survive END; the existing admission fence decides whether re-entry is available.
inline RecoveryPresentation namedPresentation (const live_compare::Status& state,
    live_compare::StartResult admission = live_compare::StartResult::started) noexcept
{
    const auto result = [&] (RecoveryAction action, const char* text)
    { return RecoveryPresentation { state.reason, action, text }; };
    if (state.active && state.signalWait) return result (RecoveryAction::none, "MATCH waits for more signal");
    if (state.active && !state.interrupted && !state.prolongedWait) return {};
    if (state.active && !state.interrupted && !state.preSelected
        && (state.loopBlock != live_compare::LoopPairingBlock::none
            || *loopRecovery (state.observation, state.reaperRestriction).instruction)) return {};
    if (state.finishing) return result (RecoveryAction::busy, "Ended; POST back to normal within 0.5 s");
    if (state.active && !state.interrupted && state.observation == Reason::contentAmbiguous)
        return { Reason::contentAmbiguous, RecoveryAction::none, "Position unconfirmed; POST plays" };
    // An uncertified AAX host looping a range observes an unidentifiable loop too, but loop playback
    // off restores the linear proof: this actionable remedy comes before any host boundary below.
    if (state.active && live_compare::isAuCycle (state.loopBlock)
        && (state.preWaiting || ! state.preAudible))
        return { Reason::cycleUnverified, RecoveryAction::cycleOff,
            state.loopBlock == live_compare::LoopPairingBlock::auCycleShort
                ? "Cycle under 0.25 s: use a longer range to compare (POST)" : "Restart playback once to compare (POST)" };
    if (state.active && state.loopBlock == live_compare::LoopPairingBlock::aaxLoop && (state.preWaiting || ! state.preAudible))
        return result (RecoveryAction::loopOff, "Loop Playback on: turn it off to compare (POST)");
    if (state.active && !state.interrupted)
        if (const auto loop = loopRecovery (state.observation, state.reaperRestriction); *loop.instruction)
            return loop;
    if (state.active && state.timingUnavailable)
        return result (RecoveryAction::none, host_availability::timingText());
    // The clock is missing on a host that has never reported one, nor its output latency: this is
    // the host's ability, so neither "restart playback" nor "select PRE again" is promised.
    if (state.active && state.clockUnavailable)
        return result (RecoveryAction::noOutputLatency, "This DAW has no verified audio clock; PRE is unavailable (POST)");
    if (state.compensationOff && (state.active || state.reason != Reason::none))
        return result (RecoveryAction::compensation, "Compensation off: enable it (POST)");
    if (state.active && state.interrupted)
        return result (RecoveryAction::checkPre, "PRE changed: check pair; END (POST)");
    if (! state.active && state.reason != Reason::none)
    {
        if (state.postActual < 1.0f || state.postTarget < 1.0f)
            return result (RecoveryAction::returnLevel, "Stopped: RETURN, then LISTEN (POST)");
        if (admission != live_compare::StartResult::started)
            return result (RecoveryAction::busy, "Comparison releasing; POST plays");
        if (state.reason == Reason::restored)
            return result (RecoveryAction::listen, "Reopened: MENU > LISTEN (POST)");
        if (state.reason == Reason::formatChanged)
            return result (RecoveryAction::listen, "Format changed: MENU > LISTEN (POST)");
        if (state.reason == Reason::pairChanged || state.reason == Reason::preUnavailable || state.reason == Reason::foreignRing)
            return result (RecoveryAction::checkPre, "PRE changed: check PAIR, MENU > LISTEN (POST)");
        return result (RecoveryAction::listen, "Stopped: MENU > LISTEN (POST)");
    }
    if (state.active && (state.observation == Reason::ceiling || state.observation == Reason::nonFinite))
        return result (RecoveryAction::checkLevels, "Check chain levels; resumes automatically (POST)");
    if (state.active && state.preSelected && state.preWaiting)
    {
        if (state.observation == Reason::stopped) return result (RecoveryAction::play, "DAW stopped. Play; check output.");
        if (state.observation == Reason::clockMissing || state.observation == Reason::projectClockMissing)
            return result (RecoveryAction::stopPlay, "Clock missing: restart playback (POST)");
        if (state.observation == Reason::blockTooLarge) return result (RecoveryAction::busy, "Block too large: reduce buffer (POST)");
        if (state.observation == Reason::foreignRing) return result (RecoveryAction::checkPre, "PRE changed: check pair; END (POST)");
        if (state.observation == Reason::notWritten) return result (RecoveryAction::automatic, preProcessingNotice);
        return result (RecoveryAction::automatic, "Timing unavailable; check PRE and play (POST)");
    }
    if (state.active && state.matchHeld && ! state.interrupted)
        return result (RecoveryAction::selectPre, "Timing unavailable; check PRE and play (POST)");
    if (state.active && state.contentHeld)
        return { contentNoticeReason (state.contentJumpLagFrames), RecoveryAction::none, chainDelayNotice() };
    return {};
}
inline const char* namedRecovery (const live_compare::Status& state) noexcept
{ return namedPresentation (state).instruction; }

// Retained revocation reasons protect the next admission; they are not current listening
// activity. Only a live session, an audio return or a still-held output needs a standing remedy.
// An actual session's terminal transition uses namedRecovery once in the existing toast rail.
inline RecoveryPresentation currentNamedPresentation (const live_compare::Status& state,
    live_compare::StartResult admission = live_compare::StartResult::started) noexcept
{
    if (state.finishing || state.active)
        return namedPresentation (state, admission);
    if (state.postActual < 1.0f || state.postTarget < 1.0f)
        return { state.reason, RecoveryAction::returnLevel, "Stopped: RETURN, then LISTEN (POST)" };
    return {};
}
inline RecoveryPresentation candidateNamedPresentation (const live_compare::Status& state,
    RecoveryPresentation current, bool candidate, bool hostInactive, bool bypassed) noexcept
{
    if (candidate && current.reason == Reason::contentAmbiguous && current.action == RecoveryAction::none)
        current.instruction = positionNotice (true);
    // An observed B/C/V output takes precedence over a PRE1/PRE2 hint.
    // Repairing a silent candidate cannot return the monitor from REFERENCE.
    if (current.reason == Reason::outputTaken && current.action == RecoveryAction::none
        && *current.instruction != 0) return current;
    if (!candidate || !state.active || state.finishing || state.interrupted || !state.prolongedWait
        || state.verdict == live_compare::Verdict::accepted) return current;
    const auto reason = state.reason != Reason::none ? state.reason : state.observation;
    if (hostInactive || bypassed)
        return { reason, RecoveryAction::checkPre, candidateRecoveryText (hostInactive, bypassed) };
    if (state.signalWait || state.loopBlock != live_compare::LoopPairingBlock::none
        || *loopRecovery (state.observation, state.reaperRestriction).instruction) return current;
    // Which PRE matters: an unwritten B input in A/B can be either one.
    if (!*current.instruction || current.action == RecoveryAction::automatic || current.action == RecoveryAction::selectPre
        || (current.action == RecoveryAction::checkPre && state.observation == Reason::notWritten))
        return { reason, RecoveryAction::checkPre, candidateRecoveryText (false, false) };
    return current;
}
}

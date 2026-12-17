#pragma once

#include "HyphaReferenceComponent.h"

// What a VERSION BLIND press and its numbered wait read from the screen state.
namespace hypha::reference_ui
{
// A C/B the user has not released refuses the press: its reservation on any transport, its
// audible output unless the DAW is playing (a live press hands that output over).
inline bool versionBlindHeldByOtherRole (const State& state) noexcept
{
    if (state.pendingAudition.intentId != 0 && state.pendingAudition.slot != 1) return true;
    const bool live = state.transportPlaying && state.playbackWait == PlaybackWait::unknown;
    return ! live && state.audibleComparisonSlot > 1;
}

// The notice for that refusal. A reservation is not sounding, so it is never called active.
inline const char* versionBlindHeldNotice (const State& state) noexcept
{
    if (state.pendingAudition.intentId != 0 && state.pendingAudition.slot != 1) return "Press A in REF first";
    return state.audibleComparisonSlot == 2 ? "C is active or queued. Press A before starting Blind Compare."
                                            : "An audition is active or queued. Press A before starting Blind Compare.";
}

// A timed-out START records the previous C/B role, not proof of current output.
inline const char* versionBlindExpiredCrossRoleNotice (const State& state, int expiredSlot) noexcept
{
    if (expiredSlot <= 1 || state.audibleComparisonSlot != expiredSlot)
        return "Press A in REF first";
    return versionBlindHeldNotice (state);
}

// The numbered wait keeps the host's last explicit stop once POST callbacks idle: Play resumes
// it. A report that lapsed while still playing keeps waiting for POST.
inline PlaybackWait versionBlindWaitFor (PlaybackWait shown, bool noHeartbeat, bool explicitHostStop, bool hostTransportReported = true) noexcept
{
    // Render samples and a recent callback do not establish playing or stopped transport.
    if (! hostTransportReported && shown != PlaybackWait::postBypassed)
        return PlaybackWait::postNotReporting;
    if (explicitHostStop && shown != PlaybackWait::postBypassed
        && (noHeartbeat || shown == PlaybackWait::postNotReporting))
        return PlaybackWait::dawStopped;
    return noHeartbeat ? PlaybackWait::postNotReporting : shown;
}
}

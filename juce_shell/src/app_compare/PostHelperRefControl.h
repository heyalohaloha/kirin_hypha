#pragma once

#include "AppCompareLimitReason.h"
#include "PostHelperLifecycle.h"
#include <array>
#include <cstdint>
#include <optional>

namespace hypha::app_compare
{
// An editor request is not a persisted setting, a transport command, or
// evidence that audio has switched. See processor ownership of the lifecycle.
enum class PostAppAction { choose, start, change, returnToA, stop, listenA, listenApp };
enum class PostAppRequestResult { unavailable, busy, accepted };

// A user can leave E while the helper's retirement mailbox is still busy.
// This affects only the local monitoring intent, never return confirmation.
constexpr bool leavesAppImmediately (PostAppAction action) noexcept
{
    return action == PostAppAction::listenA || action == PostAppAction::returnToA
        || action == PostAppAction::stop;
}
constexpr bool showsCurrentAppOutput (bool twoMix, bool hostLive, bool localAppIntent, bool retiring,
                                      std::uint64_t heard, std::uint64_t generation) noexcept
{
    return twoMix && hostLive && localAppIntent && ! retiring && heard != 0 && heard == generation;
}

struct PostAppSnapshot
{
    enum class Phase { hidden, idle, opening, choosing, ready,
                       matching, listening, recovering, unavailable };
    Phase phase = Phase::hidden;
    PostHelperLifecycle::Reason reason = PostHelperLifecycle::Reason::none;
    std::uint64_t generation = 0;
    bool aOutputConfirmed = false;
    bool localDawOutputPending = false; // local intent after selecting DAW, independent of helper retirement
    using DisplayName = std::array<char, 192>;
    DisplayName selectedName {}; // UTF-8, display only, lifetime of this choice
    bool hearingApp = false;
    std::uint8_t matchPercent = 0;
    std::int64_t selectedPid = 0;
    bool hostLive = false, dawSignal = false, appSignal = false;
    bool appFrameReceived = false; // evidence from this selection epoch, never evidence of current signal
    bool twoMix = true, matchPaused = false;
    bool awaitingAOutput = false; // a display hint, never affirmative output evidence
    float matchShortfallDb = 0.f; // only the published, same-generation match
    float peakShortfallDb = 0.f; // recently heard APP, same selection and generation
    // unlowered: the app plays from the speakers and Hypha could not turn it down.
    enum class DirectVolume { none, handedOff, confirmed, unlowered };
    DirectVolume directVolume = DirectVolume::none; // Windows only, selection-local display evidence
    bool volumeNeedsHand = false;                  // Windows only: no level can be given back safely
    std::uint64_t userVolumeChanges = 0; // Windows only: session slider changes, including unequal levels
    bool monitorLimited = false; // applies only to the current observed APP output; limitReason != none
    std::uint8_t dawTicks = 0, appTicks = 0; // accepted 100 ms windows, not present input flags
    float initialAppGainDb = 0.f; // base gain, before live output protection
    bool initialAppGainKnown = false;
    // In-memory numeric facts; no app ID/name, bytes, export or transport.
    float originalDawLufs = 0.f, originalAppLufs = 0.f;
    unsigned originalWindowTicksPerSource = 0; // zero together means absent
    std::uint64_t pendingReturnEpoch = 0; // selected epoch can be newer than this request
    bool appOutputUnconfirmed = false; // presentation only; no current completed audible native APP block
    bool rematchQueued = false; // pressed, and no DAW interval has been accepted yet (whether or not the DAW sounds)
    bool rematchCancelled = false; // the newest press ended without an accepted interval: the standing match is what it was
    bool rematchFinished = false; // the newest press has its own match now
    bool rematchMeasuring = false; // it is being measured behind the standing match, which goes on playing
    std::uint8_t rematchPercent = 0, rematchDawTicks = 0, rematchAppTicks = 0; // of that measurement only
    bool appChosen = false; // a match stands and the App's side is wanted, whether or not it can be heard now
    bool outputSilent = false; // the App is chosen and gave nothing to play: POST puts out silence, not the DAW
    bool rematchWaitsForDaw = false; // pressed; the standing match is kept until the DAW gives an interval
    bool dawRejected = false; // the last 100 ms of DAW sound was too quiet to count for matching
    // Absent until the normal publisher can supply coherent, already accepted
    // facts for the current attempt. These values cannot admit or start audio.
    struct AcceptedDirectLevelWindow
    {
        std::uint64_t comparisonGeneration, currentAttempt, acceptedAttempt;
        std::uint64_t latestVolumeChange, windowBegan, windowCompleted;
        unsigned acceptedTicksPerSource;
    };
    std::optional<AcceptedDirectLevelWindow> directLevelWindow {};
    PostHelperLifecycle::Reason replacementFailure = PostHelperLifecycle::Reason::none;
    // Same selection and generation as peakShortfallDb and matchShortfallDb.
    bool peakLossValid = false; // the 3 s window is filled
    AppLimitReason limitReason = AppLimitReason::none;
};

// Mac: while this holds, "Choose another app" leaves output and match alone until an app
// is picked. Never looser than the worker, which also keeps only an armed/listening one.
constexpr bool keepsComparisonDuringMacChoice (const PostAppSnapshot& view) noexcept
{
    return view.generation != 0 && (view.phase == PostAppSnapshot::Phase::matching
        || view.phase == PostAppSnapshot::Phase::listening);
}

constexpr const char* replacementFailureKey(PostHelperLifecycle::Reason failure) noexcept
{
    using Reason = PostHelperLifecycle::Reason;
   #if defined(__APPLE__)
    // On the Mac this is only the second chooser that did not come up, after one quiet retry.
    if (failure == Reason::appListFailed) return "The app picker did not open.";
   #else
    if (failure == Reason::appListFailed) return "App list could not load";
   #endif
    if (failure == Reason::noEligibleAppListed) return "No app listed";
    if (failure == Reason::closed) return "Selected app closed";
    if (failure == Reason::startFailure) return "Comparison did not start";
    return nullptr;
}

constexpr bool showsAppReturnPending (const PostAppSnapshot& view) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    return view.awaitingAOutput || view.pendingReturnEpoch != 0 || view.localDawOutputPending
        || (view.phase == Phase::recovering && ! view.aOutputConfirmed);
}

constexpr bool showingRematch (const PostAppSnapshot& view) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    return view.twoMix && view.matchPercent == 100 && ! showsAppReturnPending (view)
        && (view.phase == Phase::listening || view.phase == Phase::matching)
        && (view.rematchQueued || view.rematchMeasuring || view.rematchWaitsForDaw);
}

constexpr bool presentsAudibleApp(const PostAppSnapshot& view) noexcept
{
    return view.twoMix && view.phase == PostAppSnapshot::Phase::listening && view.generation
        && view.hostLive && view.hearingApp && view.appSignal && ! view.appOutputUnconfirmed
        && ! showsAppReturnPending (view) && view.matchPercent == 100;
}

// The painted APP button and its action share the same read-only decision.
// With an older retained match, opening, choosing, and ending are not offers
// to switch audio. Nothing here changes capture, permissions or a DAW action.
constexpr std::optional<PostAppAction> appSideOffer (const PostAppSnapshot& view) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    if (! view.twoMix || showsAppReturnPending (view)) return {};
    if (view.phase == Phase::idle || view.phase == Phase::unavailable) return PostAppAction::choose;
    if (view.phase == Phase::ready) return PostAppAction::start;
    if (view.phase == Phase::matching && view.matchPaused) return PostAppAction::listenApp;
    if ((view.phase == Phase::matching || view.phase == Phase::listening)
        && view.generation && view.matchPercent == 100 && ! view.hearingApp)
        return PostAppAction::listenApp;
    return {};
}

constexpr PostAppSnapshot::Phase presentPostAppPhase(PostHelperLifecycle::Phase phase,
                                                     PostHelperLifecycle::Reason reason) noexcept
{
    using Control = PostHelperLifecycle;
    using Phase = PostAppSnapshot::Phase;
    switch (phase)
    {
        case Control::Phase::idle:
            return reason == Control::Reason::none || reason == Control::Reason::returned
                || reason == Control::Reason::stopped ? Phase::idle : Phase::unavailable;
        case Control::Phase::starting: return Phase::opening;
        case Control::Phase::choosing: return Phase::choosing;
        case Control::Phase::ready: return Phase::ready;
        case Control::Phase::preparing:
        case Control::Phase::armed: return Phase::matching;
        case Control::Phase::listening: return Phase::listening;
        case Control::Phase::retiring: return Phase::recovering;
    }
    return Phase::unavailable;
}

// One message-thread sequence for observed slider changes, accepted presses
// and completed publications. Reading a snapshot again is not a new event.
class DirectLevelHistory
{
public:
    void observe(const PostAppSnapshot& view) noexcept
    {
        if (generation != view.generation)
        {
            generation = view.generation;
            moves = latestMove = began = completed = 0;
        }
        if (moves == view.userVolumeChanges) return;
        moves = view.userVolumeChanges;
        latestMove = moves ? ++sequence : 0;
        began = completed = 0;
    }

    void accepted(const PostAppSnapshot& view, std::uint64_t revision) noexcept
    {
        observe(view);
        before = revision;
        began = latestMove && !(before & 1u) ? ++sequence : 0;
        completed = 0;
    }

    void present(PostAppSnapshot& view, std::uint64_t revision, unsigned ticks) noexcept
    {
        view.directLevelWindow.reset();
        observe(view);
        if (!began || !view.initialAppGainKnown || view.directVolume == PostAppSnapshot::DirectVolume::none
            || revision <= before || revision - before != 2) return;
        if (!completed) completed = ++sequence;
        view.directLevelWindow = {{generation, began, began, latestMove, began, completed, ticks}};
    }
private:
    std::uint64_t sequence {}, generation {}, moves {}, latestMove {}, began {}, completed {}, before {};
};
}

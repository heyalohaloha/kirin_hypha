#include "PluginProcessor.h"

#include <cmath>
#include <tuple>
#include <utility>
#if defined (__APPLE__) && ! defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
 #include <time.h>
#endif

namespace
{
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
bool onPostAppControlThread() noexcept
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    return manager != nullptr && manager->isThisTheMessageThread();
}
#endif
}

#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
    && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
#define HYPHA_POST_APP_YIELD_ON_CHOICE 1
namespace hypha::app_compare { void yieldPostHelperActivationNow() noexcept; }
#endif

hypha::app_compare::PostAppRequestResult KirinHyphaProcessorBase::requestPostAppAction(
    hypha::app_compare::PostAppAction action) noexcept
{
    using Result = hypha::app_compare::PostAppRequestResult;
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && onPostAppControlThread() && postAppPort
        && postAppPort->authenticatedProduct())
    {
        using Action = hypha::app_compare::PostAppAction;
        if (meterContextPreference() != hypha::meter_context::MeterContext::twoMix
            && (action == Action::choose || action == Action::start
                || action == Action::change || action == Action::listenApp))
            return Result::unavailable;
        // The DAW is heard already, so DAW ends only the rematch that waits; the standing match and the sound stay.
        if (action == Action::listenA && ! appRefOutput.wantsApp()
            && appRefOutput.cancelWaitingMatch (postAppPort->snapshot().generation)) return Result::accepted;
        if (hypha::app_compare::leavesAppImmediately (action))
        {
            appRefOutput.chooseApp (false);
            postAppLocalDawWitness.begin (hostProcessHeartbeatValue());
        }
        const auto before = postAppPort->snapshot();
        if (hypha::app_compare::leavesAppImmediately (action)) localDawGeneration = before.generation;
        if (action == Action::change && ! before.generation)
            return Result::busy; // no generation to bind a return witness to
       #if defined (_WIN32)
        if (action == Action::change && before.matchPercent == 100
            && ! hypha::app_compare::showsAppReturnPending (before))
            return postAppPort->previewReplacement(); // no route or return mutation on open/cancel
       #endif
       #if defined (HYPHA_POST_APP_YIELD_ON_CHOICE)
        // The user's own choice, on the host main thread: let the helper come
        // forward before the worker can start it (macOS 14 cooperative activation).
        if (action == Action::choose || action == Action::start || action == Action::change)
            hypha::app_compare::yieldPostHelperActivationNow();
       #endif
        const auto result = postAppPort->request(action);
        if (result == Result::accepted)
        {
           #if defined (__APPLE__)
            // The worker keeps the comparison while its second chooser is open, and moves the
            // route and the return witness itself once an app is picked. Cancel changes nothing.
            if (action == Action::change && hypha::app_compare::keepsComparisonDuringMacChoice (before))
                return result;
           #endif
            if (action == Action::change) appRefOutput.chooseDifferentApp();
            if (action == Action::choose || action == Action::start || action == Action::listenApp)
            {
                postAppLocalDawWitness.cancel();
                appRefOutput.chooseApp (true);
            }
            // Selection never owns the return witness of a pending retirement.
            if (action == Action::listenA || action == Action::listenApp) return result;
            const bool returning = action == hypha::app_compare::PostAppAction::returnToA
                || action == hypha::app_compare::PostAppAction::stop
                || action == hypha::app_compare::PostAppAction::change;
            // Reopening the picker is not proof of ordinary A. Preserve
            // the previous request even if a mailbox snapshot was busy.
            if (! returning && (before.awaitingAOutput
                || before.phase == hypha::app_compare::PostAppSnapshot::Phase::hidden))
                return result;
            bindPostAppReturn (returning ? before.generation : 0);
        }
        return result;
    }
#else
    juce::ignoreUnused(action);
#endif
    return Result::unavailable;
}

hypha::app_compare::PostAppRequestResult KirinHyphaProcessorBase::requestPostAppInPlaceMatch(
    std::uint64_t expectedGeneration, std::int64_t expectedPid) noexcept
{
    using Result = hypha::app_compare::PostAppRequestResult;
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    // postAppSnapshot uses the existing product port, thread and current-role checks.
    // Do not send a helper/permission/selection command for an in-place match.
    const auto current = postAppSnapshot();
    if (current.generation != expectedGeneration || current.selectedPid != expectedPid
        || ! hypha::app_compare::offersInPlaceMatch (current))
        return Result::unavailable;
   #if defined (__APPLE__) && ! defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    const auto nowNs = ::clock_gettime_nsec_np (CLOCK_UPTIME_RAW);
   #else
    const auto nowNs = hypha::live_compare::callbackWallNanos();
   #endif
    const auto factsAtPress = appRefOutput.matchFactsRevision();
    if (! appRefOutput.requestExistingMatch (expectedGeneration, nowNs)) return Result::busy;
    directLevelHistory.accepted (current, factsAtPress);
    return Result::accepted;
#else
    juce::ignoreUnused(expectedGeneration, expectedPid);
    return Result::unavailable;
#endif
}

hypha::app_compare::PostAppSnapshot KirinHyphaProcessorBase::postAppSnapshot() const noexcept
{
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && onPostAppControlThread() && postAppPort
        && postAppPort->authenticatedProduct())
    {
        const auto snapshot = postAppPort->snapshot();
        const auto facts = currentPostAppHostFacts();
        const bool current = facts.currentCallback() && appRefOutput.preparedFor (facts.hostFormatGeneration);
        const auto heard = current ? appRefOutput.observedOutputEpoch() : 0;
        auto view = hypha::app_compare::presentAuthenticatedPostAppSnapshot(
            snapshot, facts.hostLive, heard, facts.aEpoch);
        using Phase = hypha::app_compare::PostAppSnapshot::Phase;
        // One look at the audio thread's proof, kept over the instants in which it cannot be read.
        const bool heardNow = heard != 0 && heard == snapshot.generation
            && postAppNativeAudition.current (facts.hostCallback, facts.hostLive, heard,
                                              facts.hostFormatGeneration, facts.callbackBoundary)
            && appRefOutput.observedOutputEpoch() == heard && hostProcessHeartbeatValue() == facts.hostCallback;
        const auto steady = postAppOutputHold.observe ({ current && appRefOutput.wantsApp()
                && ! hypha::app_compare::showsAppReturnPending (view), facts.hostLive, heardNow,
            appRefOutput.appSignal(), snapshot.generation, facts.hostFormatGeneration }, hypha::live_compare::callbackWallNanos());
        if (snapshot.phase == Phase::idle && snapshot.generation && facts.hostLive)
            view.aOutputConfirmed = facts.aEpoch == snapshot.generation;
        if (snapshot.phase == Phase::listening && ! snapshot.hearingApp
            && snapshot.matchPercent == 100 && snapshot.generation != 0)
            view.phase = Phase::listening; // keep listenA distinct from an unfinished match
        if (steady.heard && view.phase == Phase::matching && snapshot.matchPercent == 100)
            view.phase = Phase::listening; // the proof of one block is missing, not the sound
        view.twoMix = meterContextPreference() == hypha::meter_context::MeterContext::twoMix;
        view.hostLive = facts.hostLive;
        view.localDawOutputPending = postAppLocalDawWitness.pending (facts.hostCallback, facts.hostLive,
            facts.hostFormatGeneration, facts.callbackBoundary);
        view.matchPaused = view.phase == Phase::matching && ! appRefOutput.wantsApp()
            && view.matchPercent < 100 && appRefOutput.matchPercent() < 100; // complete by now: the snapshot was only taken before that
        if (view.matchPaused) view.matchPercent = 0;
        view.hearingApp = view.phase == hypha::app_compare::PostAppSnapshot::Phase::listening
            && hypha::app_compare::showsCurrentAppOutput (view.twoMix, facts.hostLive,
                appRefOutput.wantsApp(), view.awaitingAOutput || view.pendingReturnEpoch != 0,
                steady.heard ? view.generation : 0, view.generation);
        view.appOutputUnconfirmed = appRefOutput.wantsApp() && ! hypha::app_compare::showsAppReturnPending (view) && ! steady.heard;
        view.appChosen = current && appRefOutput.wantsApp() && view.matchPercent == 100
            && ! hypha::app_compare::showsAppReturnPending (view);
        view.outputSilent = view.appChosen && facts.hostLive && ! steady.heard && appRefOutput.outputSilenced();
        if (! current && appRefOutput.armed()) view.matchPercent = view.appTicks = view.dawTicks = 0;
        if (view.hearingApp && view.matchPercent == 100)
        {
            const auto loss = appRefOutput.lossDisplay (view.generation);
            view.peakShortfallDb = loss.peakShortfallDb;
            view.peakLossValid = loss.peakLossValid;
            view.limitReason = loss.reason;
        }
        else view.peakShortfallDb = 0.f;
        // Never the momentary gain: the look-ahead limiter touches most songs for an instant.
        view.monitorLimited = view.limitReason != hypha::app_compare::AppLimitReason::none;
        directLevelHistory.observe (view);
        if (view.matchPercent == 100 && view.twoMix && view.hostLive && ! view.awaitingAOutput)
        {
            const auto publication = appRefOutput.matchFactsRevision();
            const auto initial = appRefOutput.initialMatchDisplay (view.generation);
            view.matchShortfallDb = initial.shortfallDb;
            view.initialAppGainDb = initial.baseGainDb;
            view.initialAppGainKnown = initial.known;
            if (initial.known && view.directVolume != hypha::app_compare::PostAppSnapshot::DirectVolume::none
                && publication == appRefOutput.matchFactsRevision()
                && postAppPort->snapshot().userVolumeChanges == view.userVolumeChanges)
                directLevelHistory.present (view, publication, initial.acceptedTicksPerSource);
            if (initial.known && appRefOutput.productFrameAccepted (view.generation)
                && view.directVolume == hypha::app_compare::PostAppSnapshot::DirectVolume::none)
            {
                view.originalDawLufs = initial.originalDawLufs;
                view.originalAppLufs = initial.originalAppLufs;
                view.originalWindowTicksPerSource = initial.acceptedTicksPerSource;
            }
        }
        view.appFrameReceived = current && view.twoMix && view.hostLive && !view.awaitingAOutput
            && view.selectedPid > 1 && view.generation != 0
            && appRefOutput.productFrameAccepted (view.generation);
        view.dawSignal = current && facts.hostLive && appRefOutput.dawSignal();
        view.appSignal = current && facts.hostLive && view.selectedPid > 1 && (steady.heard ? steady.signal : appRefOutput.appSignal());
        const auto accepted = current ? appRefOutput.pairedSignals (view.generation) : 0u; // bit 0: the DAW side counted
        view.dawRejected = accepted != 0 && (accepted & 1u) == 0;
        // A DAW that sounds now ends the wait with its next interval: nobody has to be asked for anything.
        using Turn = hypha::app_compare::ExistingMatchTurn;
        const auto turn = current && view.twoMix && ! hypha::app_compare::showsAppReturnPending (view)
            ? appRefOutput.rematchTurn (view.generation) : Turn::View {};
        view.rematchQueued = turn.waiting();
        view.rematchCancelled = turn.phase == Turn::Phase::cancelled;
        view.rematchFinished = turn.phase == Turn::Phase::finished;
        view.rematchMeasuring = turn.measuring();
        if (view.rematchMeasuring)
        {
            const auto measured = appRefOutput.rematchProgress (view.generation);
            view.rematchPercent = measured.percent;
            view.rematchDawTicks = measured.dawTicks;
            view.rematchAppTicks = measured.appTicks;
        }
        view.rematchWaitsForDaw = view.rematchQueued && (! view.dawSignal || view.dawRejected);
        return view;
    }
#endif
    return {};
}


#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaProcessorBase::bindPostAppReturn (std::uint64_t epoch) noexcept
{
    postAppReturnRequested.store (0, std::memory_order_release);
    const auto after = hostProcessHeartbeatValue();
    postAppReturnAfterCallback.store (after, std::memory_order_relaxed);
    if (epoch) postAppIdleWait.begin (epoch, after);
    postAppReturnRequested.store (epoch, std::memory_order_release);
}

void KirinHyphaProcessorBase::refreshPostAppReturn (const hypha::app_compare::PostAppSnapshot& app) noexcept
{
    const auto requested = postAppReturnRequested.load (std::memory_order_acquire);
    // A newer picker alone is not a new selection. A busy mailbox can also
    // supply an empty snapshot. Neither may retire the current request.
    if (app.selectedPid > 1)
    {
        if (localDawGeneration && app.generation > localDawGeneration)
        {
            postAppLocalDawWitness.cancel();
            localDawGeneration = 0;
        }
        if (! app.pendingReturnEpoch && requested && app.generation > requested)
            postAppReturnRequested.store (0, std::memory_order_release);
    }
    if (hypha::app_compare::shouldBindAppReturnRequest (app.pendingReturnEpoch, requested))
        bindPostAppReturn (app.pendingReturnEpoch);
}

hypha::app_compare::PostAppHostFacts KirinHyphaProcessorBase::currentPostAppHostFacts() const noexcept
{
    // The rate, the prepare that set it and that prepare's callback boundary are one set
    // (PreparedFormat), written together under handleLock at the end of every prepare and read
    // here under it, before and after the callback facts. A prepare in between makes this whole
    // read unusable (v392l); A evidence from a callback before the prepare is not A (v392m).
    const auto preparedRate = [this]
    {
        const juce::ScopedLock sl (handleLock);
        return std::tuple<std::uint64_t, double, std::uint64_t> { preparedFormat.generation, preparedFormat.sampleRate,
                                                                  preparedFormat.callbackBoundary };
    };
    const auto format = preparedRate();
    const auto host = hostProcessHeartbeatValue();
    const auto requested = postAppReturnRequested.load (std::memory_order_acquire);
    const auto after = postAppReturnAfterCallback.load (std::memory_order_relaxed);
    auto result = postAppOutputWitness.read (host, heartbeatLive(), requested, after);
    if (hostProcessHeartbeatValue() != host)
        result = {host, 0, 0, result.hostLive};
    if (preparedRate() != format)
        return { host, 0, 0, result.hostLive }; // no rate, no A evidence from across a prepare
    const auto [generation, rate, boundary] = format;
    if (result.aCallback <= boundary)
        result = { result.hostCallback, 0, 0, result.hostLive };
    if (requested && ! result.aEpoch && postAppIdleWait.expired (requested, host, result.hostLive)
        && appRefOutput.readerFenced() && hostProcessHeartbeatValue() == host)
        result.idleDismissal = requested;
    if (generation != 0 && std::isfinite (rate) && rate > 0.0 && rate < 1.0e6)
    {
        // The render compares the exact rate: a fractional one is named unsupported, not rounded.
        result.hostRateHz = rate == std::floor (rate) ? static_cast<std::uint32_t> (rate)
                                                      : hypha::app_compare::unsupportedHostRateHz;
        result.hostFormatGeneration = generation;
        result.callbackBoundary = boundary;
    }
    return result;
}
#endif

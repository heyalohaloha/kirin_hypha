#include "PluginProcessor.h"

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
        if (action == Action::listenA) appRefOutput.chooseApp (false);
        const auto before = postAppPort->snapshot();
        if (action == Action::change && ! before.generation)
            return Result::busy; // no generation to bind a return witness to
       #if defined (HYPHA_POST_APP_YIELD_ON_CHOICE)
        // The user's own choice, on the host main thread: let the helper come
        // forward before the worker can start it (macOS 14 cooperative activation).
        if (action == Action::choose || action == Action::start || action == Action::change)
            hypha::app_compare::yieldPostHelperActivationNow();
       #endif
        const auto result = postAppPort->request(action);
        if (result == Result::accepted)
        {
            if (action == Action::change) appRefOutput.chooseDifferentApp();
            if (action == Action::choose || action == Action::start || action == Action::listenApp)
                appRefOutput.chooseApp (true);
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
            postAppReturnRequested.store(0, std::memory_order_release);
            postAppReturnAfterCallback.store(hostProcessHeartbeatValue(), std::memory_order_relaxed);
            postAppReturnRequested.store(returning ? before.generation : 0, std::memory_order_release);
        }
        return result;
    }
#else
    juce::ignoreUnused(action);
#endif
    return Result::unavailable;
}

hypha::app_compare::PostAppSnapshot KirinHyphaProcessorBase::postAppSnapshot() const noexcept
{
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && onPostAppControlThread() && postAppPort
        && postAppPort->authenticatedProduct())
    {
        const auto snapshot = postAppPort->snapshot();
        const auto facts = currentPostAppHostFacts();
        const auto heard = appRefOutput.observedOutputEpoch();
        auto view = hypha::app_compare::presentAuthenticatedPostAppSnapshot(
            snapshot, facts.hostLive, heard, facts.aEpoch);
        using Phase = hypha::app_compare::PostAppSnapshot::Phase;
        if (snapshot.phase == Phase::listening && ! snapshot.hearingApp
            && snapshot.matchPercent == 100 && snapshot.generation != 0)
            view.phase = Phase::listening; // keep listenA distinct from an unfinished match
        view.twoMix = meterContextPreference() == hypha::meter_context::MeterContext::twoMix;
        view.hostLive = facts.hostLive;
        view.matchPaused = view.phase == Phase::matching && ! appRefOutput.wantsApp()
            && view.matchPercent < 100;
        if (view.matchPaused) view.matchPercent = 0;
        view.hearingApp = view.phase == hypha::app_compare::PostAppSnapshot::Phase::listening
            && view.twoMix && facts.hostLive && heard != 0 && heard == view.generation;
        view.monitorLimited = view.hearingApp && appRefOutput.monitorLimited();
        view.peakShortfallDb = view.hearingApp && view.matchPercent == 100
            ? appRefOutput.peakShortfallDb (view.generation) : 0.f;
        if (view.matchPercent == 100 && view.twoMix && view.hostLive && ! view.awaitingAOutput)
        {
            const auto initial = appRefOutput.initialMatchDisplay (view.generation);
            view.matchShortfallDb = initial.shortfallDb;
            view.initialAppGainDb = initial.baseGainDb;
            view.initialAppGainKnown = initial.known;
        }
        view.dawSignal = facts.hostLive && appRefOutput.dawSignal();
        view.appSignal = facts.hostLive && view.selectedPid > 1 && appRefOutput.appSignal();
        return view;
    }
#endif
    return {};
}


#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
hypha::app_compare::PostAppHostFacts KirinHyphaProcessorBase::currentPostAppHostFacts() const noexcept
{
    const auto host = hostProcessHeartbeatValue();
    const auto requested = postAppReturnRequested.load (std::memory_order_acquire);
    const auto after = postAppReturnAfterCallback.load (std::memory_order_relaxed);
    const auto result = postAppOutputWitness.read (host, heartbeatLive(), requested, after);
    if (hostProcessHeartbeatValue() != host)
        return {host, 0, 0, result.hostLive};
    return result;
}
#endif

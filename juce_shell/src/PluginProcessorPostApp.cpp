#include "PluginProcessor.h"

namespace
{
#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
bool onPostAppControlThread() noexcept
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    return manager != nullptr && manager->isThisTheMessageThread();
}
#endif
}

hypha::app_compare::PostAppRequestResult KirinHyphaProcessorBase::requestPostAppAction(
    hypha::app_compare::PostAppAction action) noexcept
{
    using Result = hypha::app_compare::PostAppRequestResult;
#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && onPostAppControlThread() && postAppPort
        && postAppPort->authenticatedProduct())
    {
        const auto before = postAppPort->snapshot();
        const auto result = postAppPort->request(action);
        if (result == Result::accepted)
        {
            const bool returning = action == hypha::app_compare::PostAppAction::returnToA
                || action == hypha::app_compare::PostAppAction::stop;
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
#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && onPostAppControlThread() && postAppPort
        && postAppPort->authenticatedProduct())
    {
        const auto snapshot = postAppPort->snapshot();
        const auto facts = currentPostAppHostFacts();
        return hypha::app_compare::presentAuthenticatedPostAppSnapshot(
            snapshot, facts.hostLive, appRefOutput.observedOutputEpoch(), facts.aEpoch);
    }
#endif
    return {};
}


#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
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

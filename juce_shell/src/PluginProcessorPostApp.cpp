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
            postAppReturnObserved.store(0, std::memory_order_release);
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
        const auto observed = postAppReturnObserved.load(std::memory_order_acquire);
        const auto witnessCallback = postAppReturnCallback.load(std::memory_order_relaxed);
        const auto requestedAfter = postAppReturnAfterCallback.load(std::memory_order_relaxed);
        const bool current = witnessCallback > requestedAfter && witnessCallback == hostProcessHeartbeatValue()
            && observed == postAppReturnRequested.load(std::memory_order_acquire);
        return hypha::app_compare::presentAuthenticatedPostAppSnapshot(
            snapshot, heartbeatLive(), appRefOutput.observedOutputEpoch(), current ? observed : 0);
    }
#endif
    return {};
}

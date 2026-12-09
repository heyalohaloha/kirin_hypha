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
        return postAppPort->request(action);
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
        return hypha::app_compare::presentAuthenticatedPostAppSnapshot(
            postAppPort->snapshot(), heartbeatLive(), appRefOutput.observedOutputEpoch());
#endif
    return {};
}

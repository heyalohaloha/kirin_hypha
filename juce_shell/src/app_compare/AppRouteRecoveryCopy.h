#pragma once
#include "PostHelperLifecycle.h"
namespace hypha::app_compare
{
// Change in an authenticated route retires the existing comparison, not an
// implicit new grant. Copy only: the owner controls actual return and restart.
constexpr bool requiresFreshMatchAfterRouteLoss(PostHelperLifecycle::Reason why) noexcept
{
    using Reason=PostHelperLifecycle::Reason;
    switch (why)
    {
    case Reason::closed: case Reason::hostRateChanged: case Reason::outputDeviceChanged:
    case Reason::windowsOutputInvalidated: case Reason::helperExited:
    case Reason::deadline: case Reason::owner: case Reason::permission:
        return true;
    default: return false;
    }
}
constexpr const char* routeRecoveryMatchKey(PostHelperLifecycle::Reason why,bool returning) noexcept
{
    return !returning && requiresFreshMatchAfterRouteLoss(why)
        ? "Choose the app again and match levels anew." : nullptr;
}
}

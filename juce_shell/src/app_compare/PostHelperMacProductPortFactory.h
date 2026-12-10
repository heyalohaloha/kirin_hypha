#pragma once

#include "PostHelperProcessorPort.h"
#include <memory>

#if defined(__APPLE__) && defined(HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
namespace hypha::app_compare
{
class RefOutput;
// Defined by the explicitly linked production service. Construct on the
// message thread, retaining one non-RT worker and no QA endpoint. Return
// null if verified native admission is unavailable. Creating a port does
// not launch a helper, grant capture permission or route E. When the host
// is quiescent, destroying the port must stop/join the owner before freeing it.
std::unique_ptr<PostHelperProcessorPort> makeVerifiedMacPostAppProductPort(RefOutput&) noexcept;
}
#endif

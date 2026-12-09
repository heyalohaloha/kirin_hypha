#pragma once

#include "PostHelperProductBundle.h"

#if defined(__APPLE__)
#include <Security/SecRequirement.h>

namespace hypha::app_compare
{
// Worker thread only. releaseRequirement is supplied by trusted product
// configuration, never by the bundle, UI, project or helper command line.
// This checks the installed files. A running child must separately be
// verified before admission to the private control channel.
PostHelperBundleAdmission inspectPostHelperMacBundle(std::string_view expectedProductVersion,
                                                    SecRequirementRef releaseRequirement) noexcept;
}
#endif

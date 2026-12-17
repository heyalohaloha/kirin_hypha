#pragma once

#include "PostHelperProductBundle.h"
#include <cstdint>

#if defined(__APPLE__)
namespace hypha::app_compare
{
// Worker thread only. The release requirement is fixed by this product.
// This checks the installed files. Verify the running child separately
// before admitting it to the private control channel.
PostHelperBundleAdmission inspectPostHelperMacBundle(std::string_view expectedProductVersion) noexcept;

struct PostHelperSpawnIdentity
{
    int pid = -1;
    std::uint64_t birthSeconds = 0;
    std::uint32_t birthMicros = 0;
};
// The worker snapshots the actual spawned child, not a PID supplied by UI
// or by an incoming message. Rechecking must never start/stop the child.
PostHelperSpawnIdentity readPostHelperSpawnIdentity(int spawnedPid) noexcept;
bool verifyRunningPostHelper(PostHelperSpawnIdentity expectedChild) noexcept;
}
#endif

#pragma once

#include "PostHelperMacBundleInspection.h"
#include "PostHelperLifecycle.h"

#if defined(__APPLE__)
namespace hypha::app_compare
{
struct PostHelperMacLaunch
{
    enum class State { notRequested, bundleRejected, endpointFailed, spawnFailed, spawnedNotAdmitted };
    State state = State::notRequested;
    PostHelperBundleAdmission bundle = PostHelperBundleAdmission::missing;
    int pid = -1, fd = -1;
};

// Worker only. Consume the launch action from one verified user selection.
// A returned descriptor is not an admitted session. Prove running child and
// private hello first. The owner keeps the fd and must arrange child reaping.
PostHelperMacLaunch launchPostHelperMac(PostHelperLifecycle::Outcome ownerDecision,
                                      std::string_view productVersion) noexcept;

// Still worker only: false means retire the unadmitted child, not retry on
// another endpoint. Success means the control channel only.
bool verifyPostHelperMacHello(const PostHelperMacLaunch& launched,
                              PostHelperSpawnIdentity child, std::uint64_t epoch) noexcept;

// Retire by closing just our private channel. Poll the owned child without
// waiting on the message or audio thread. Never signal a reused/global PID.
void closePostHelperMacChannel(PostHelperMacLaunch& launched) noexcept;
bool pollPostHelperMacRetired(PostHelperMacLaunch& launched) noexcept;
}
#endif

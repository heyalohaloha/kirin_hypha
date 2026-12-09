#pragma once

#include "PostHelperRefControl.h"

namespace hypha::app_compare
{
// Exclusive processor-owned control binding. No editor setter, test endpoint,
// launch handle or audio thread access. The concrete worker is not installed
// until the product implementation can verify the deployed helper.
class PostHelperProcessorPort
{
public:
    virtual ~PostHelperProcessorPort() = default;
    // Cached verified product identity, not a path/marker guess. Revoke on
    // lost proof; an active session additionally needs the authenticated peer.
    virtual bool authenticatedProduct() const noexcept = 0;
    virtual PostAppRequestResult request(PostAppAction) noexcept = 0;
    virtual PostAppSnapshot snapshot() const noexcept = 0;
};

constexpr PostAppSnapshot presentAuthenticatedPostAppSnapshot(
    PostAppSnapshot result, bool heartbeat, std::uint64_t observedEpoch) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    if (result.phase == Phase::hidden)
        return {};
    if (result.generation == 0 && result.phase != Phase::idle && result.phase != Phase::unavailable)
        return {};
    if (result.phase == Phase::listening && (! heartbeat || observedEpoch != result.generation))
        result.phase = Phase::matching;
    // The boundary cannot report A until its real output witness is wired.
    result.aOutputConfirmed = false;
    return result;
}
}

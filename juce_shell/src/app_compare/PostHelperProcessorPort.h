#pragma once

#include "PostHelperRefControl.h"

namespace hypha::app_compare
{
// Exclusive processor-owned control binding. No editor setter, test endpoint,
// launch handle or audio thread access. The concrete worker is not installed
// until the product implementation can verify the deployed helper.
struct PostAppHostFacts
{
    std::uint64_t hostCallback = 0, aEpoch = 0, aCallback = 0;
    bool hostLive = false;
    std::uint32_t hostRateHz = 0; // prepared rate the APP render compares against
    std::uint64_t hostFormatGeneration = 0; // the prepare of that rate; 0 with the rate when unknown
    std::uint64_t idleDismissal = 0; // no callback, never affirmative A evidence
    std::uint64_t callbackBoundary = 0;
    bool currentCallback() const noexcept { return hostFormatGeneration && hostCallback > callbackBoundary; }
};

// A prepared rate that is not whole hertz: never equal to a capture rate, never converted.
inline constexpr std::uint32_t unsupportedHostRateHz = 0xffffffffu;

class PostHelperProcessorPort
{
public:
    virtual ~PostHelperProcessorPort() = default;
    // Cached verified product identity, not a path/marker guess. Revoke on
    // lost proof; an active session additionally needs the authenticated peer.
    virtual bool authenticatedProduct() const noexcept = 0;
    virtual PostAppRequestResult request(PostAppAction) noexcept = 0;
    virtual PostAppSnapshot snapshot() const noexcept = 0;
    virtual PostAppRequestResult previewReplacement() noexcept { return PostAppRequestResult::unavailable; }
    virtual void observeHost(PostAppHostFacts) noexcept {}
};

constexpr PostAppSnapshot presentAuthenticatedPostAppSnapshot(
    PostAppSnapshot result, bool heartbeat, std::uint64_t observedEpoch,
    std::uint64_t actualAOutputEpoch = 0) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    if (result.phase == Phase::hidden)
        return {};
    if (result.generation == 0 && result.phase != Phase::idle && result.phase != Phase::unavailable)
        return {};
    if (result.phase == Phase::listening && (! heartbeat || observedEpoch != result.generation))
        result.phase = Phase::matching;
    // A stop/return needs a fresh ordinary-Post callback, not E going quiet.
    result.aOutputConfirmed = result.phase == Phase::recovering && heartbeat
        && actualAOutputEpoch != 0 && actualAOutputEpoch == result.generation;
    return result;
}
}

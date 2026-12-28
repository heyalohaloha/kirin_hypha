#pragma once
#include <cstdint>
#include <string_view>
namespace hypha::signal_product {
// Control-thread diagnostic deduplication only. A changed stage is useful evidence;
// repeating an already observed stage in one attempt is not another attempt.
inline constexpr const char* cubaseMissingStoppedClock = "BLOCKED CUBASE NATIVE CLOCK UNVERIFIED";
constexpr const char* cubaseGeometryWaitReason (bool nativeClock) noexcept
{
    return nativeClock ? "BLOCKED CUBASE STOPPED TIMING" : cubaseMissingStoppedClock;
}
constexpr bool cubaseBeforeEndpointIdentity (std::string_view reason) noexcept
{
    return reason == "BLOCKED CUBASE NO RECENT PROCESSING" || reason == cubaseMissingStoppedClock;
}
constexpr std::uint16_t cubaseAdmissionObservationStage (std::string_view reason) noexcept
{
    return reason == "BLOCKED CUBASE STOPPED TIMING" ? 2u
         : reason == "BLOCKED CUBASE READING PAIR" ? 4u
         : reason == "BLOCKED IDENTITY" ? 8u
         : reason == "BLOCKED CUBASE OBSERVATION CHANGED" ? 16u
         : reason == "CUBASE_GEOMETRY_ONLY" || reason == "BLOCKED CUBASE GEOMETRY ONLY" ? 32u
         : reason == "BLOCKED CUBASE NO RECENT PROCESSING" ? 64u
         : reason == cubaseMissingStoppedClock ? 128u
         : 1u;
}
// A Sonar family label is not host identity. Keep the two materially
// different recovery paths separate in the existing opt-in admission receipt.
constexpr std::uint16_t sonarStoppedObservationStage (std::string_view reason) noexcept
{
    return reason == "BLOCKED SONAR NO RECENT PROCESSING" ? 2u
         : reason == "BLOCKED SONAR DEVICE BUFFER" ? 4u
         : 0u;
}
// Preserve absence of a selected-PRE registry observation as an explicit
// stage, not as a claim that no PRE plug-in exists in this DAW.
constexpr const char* selectedPreReceipt (std::string_view why, bool exactObserved, bool postAttempt) noexcept
{
    if (! postAttempt) return nullptr;
    if (exactObserved) return "exact_registry_observed";
    if (why == "BLOCKED STUDIO PRO DEVICE BUFFER" || why == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY"
        || why == "BLOCKED SONAR DEVICE BUFFER" || why == "BLOCKED CUBASE DEVICE BUFFER")
        return "not_reached_device_buffer";
    if (cubaseBeforeEndpointIdentity (why) || why == "BLOCKED CUBASE STOPPED TIMING"
        || why == "BLOCKED CUBASE READING PAIR" || why == "BLOCKED CUBASE OBSERVATION CHANGED"
        || why == "CUBASE_GEOMETRY_ONLY" || why == "BLOCKED CUBASE GEOMETRY ONLY")
        return "not_reached_stopped_route";
    return nullptr;
}
template <class Key>
struct AdmissionObservationStages
{
    Key last {};
    std::uint16_t seen {};
    bool first (const Key& key, bool rejected, std::uint16_t stage = 1u) noexcept
    {
        if (! rejected) { seen = 0; return false; }
        if (! seen || last != key) { last = key; seen = 0; }
        if (seen & stage) return false;
        seen |= stage;
        return true;
    }
};
}

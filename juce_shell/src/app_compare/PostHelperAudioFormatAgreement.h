#pragma once

#include "PostHelperPrivateHello.h"
#include "../HyphaAppCompareReceiver.h"

namespace hypha::app_compare
{
// Format only. No input, process identity, user selection, consent or audio
// readiness may be inferred from a matching format.
struct PostHelperAudioFormatOffer
{
    std::uint64_t controlEpoch = 0;
    kirin::app_compare::wire::Identity identity {};
    std::uint32_t rateHz = 0, clockDomain = 0;
    kirin::app_compare::wire::Layout layout {};
};

constexpr kirin::app_compare::Receiver<>::Format agreePostHelperAudioFormat(
    PostHelperHello verified, PostHelperAudioFormatOffer offered,
    PostHelperAudioFormatOffer expected, std::uint64_t localMaximumAgeNs) noexcept
{
    namespace wire = kirin::app_compare::wire;
    const auto& id = offered.identity;
    if (verified.kind != PostHelperHelloKind::offer || verified.epoch == 0
        || (verified.challengeLow | verified.challengeHigh) == 0
        || verified.epoch != offered.controlEpoch || verified.epoch != expected.controlEpoch
        || id.sessionLow != verified.challengeLow || id.sessionHigh != verified.challengeHigh
        || id.sessionLow != expected.identity.sessionLow || id.sessionHigh != expected.identity.sessionHigh
        || id.generation == 0 || id.generation != expected.identity.generation
        || id.formatGeneration == 0 || id.formatGeneration != expected.identity.formatGeneration
        || offered.rateHz != expected.rateHz || offered.clockDomain != expected.clockDomain
        || offered.layout != expected.layout || localMaximumAgeNs == 0
        || (offered.rateHz != 44100 && offered.rateHz != 48000 && offered.rateHz != 96000)
        || offered.clockDomain == 0
        || (offered.layout != wire::Layout::mono && offered.layout != wire::Layout::stereoLR))
        return {};
    return {id, offered.rateHz, offered.clockDomain, offered.layout, localMaximumAgeNs};
}
// Mac product formatGeneration is the verified default output device ID.
constexpr bool confirmedMacOutputDeviceChange(
        PostHelperHello verified, const PostHelperAudioFormatOffer& offered,
        PostHelperAudioFormatOffer expected, std::uint64_t ageNs) noexcept
{
    const auto was = offered.identity.formatGeneration;
    const auto now = expected.identity.formatGeneration;
    if (was == 0 || now == 0 || was == now)
        return false;
    // Do not diagnose route change on mixed lifetime, unknown permission,
    // rate mismatch or invalid format. This predicate is not admission.
    expected.identity.formatGeneration = was;
    return agreePostHelperAudioFormat(verified, offered, expected, ageNs).rateHz != 0;
}

// The independent host expectation remains live for the entire epoch. Never
// accept old PCM after host format or freshness limits have changed.
template<class ReceiverFormat>
constexpr bool stillMatchesPostHelperAudioFormat(
    const ReceiverFormat& armed, std::uint64_t epoch,
    PostHelperAudioFormatOffer expected, std::uint64_t maximumAgeNs) noexcept
{
    return epoch != 0 && epoch == expected.controlEpoch
        && armed.id.sessionLow == expected.identity.sessionLow
        && armed.id.sessionHigh == expected.identity.sessionHigh
        && armed.id.generation == expected.identity.generation
        && armed.id.formatGeneration == expected.identity.formatGeneration
        && armed.rateHz != 0 && armed.rateHz == expected.rateHz
        && armed.clockDomain == expected.clockDomain && armed.layout == expected.layout
        && armed.maximumAgeNs != 0 && armed.maximumAgeNs <= maximumAgeNs;
}

}

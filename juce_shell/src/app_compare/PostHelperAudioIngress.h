#pragma once

#include "AppCompareRefOutput.h"
#include "PostHelperPrivateHello.h"
#include "PostHelperRefCommands.h"

namespace hypha::app_compare
{
enum class PostHelperAudioResult { inactive, rejected, forwarded };

// Worker-owned only. "admitted" carries the selected source's independently
// approved format, not the incoming block's claims. The real receiver keeps
// its existing control, sequence, clock-age and continuity checks.
inline PostHelperAudioResult forwardAdmittedPostHelperAudio(
    RefOutput& output, PostHelperHello verified, const RefOutput::Format& admitted,
    PostHelperRefCommands::CaptureAdmission permission,
    const std::uint8_t* packet, std::size_t size, std::uint64_t nowNs) noexcept
{
    namespace wire = kirin::app_compare::wire;
    if (verified.kind != PostHelperHelloKind::offer || ! allowedPostHelperHello(verified)
        || ! output.armedForIngress(verified.epoch) || nowNs == 0
        || admitted.id.sessionLow != verified.challengeLow
        || admitted.id.sessionHigh != verified.challengeHigh
        || admitted.id.generation == 0 || admitted.id.formatGeneration == 0)
        return PostHelperAudioResult::inactive;
    if (permission != PostHelperRefCommands::CaptureAdmission::userPermitted)
    {
        output.stop();
        return PostHelperAudioResult::rejected;
    }
    wire::Audio decoded {};
    if (wire::decodeAudio(packet, size, decoded) != wire::Error::none
        || decoded.identity.sessionLow != admitted.id.sessionLow
        || decoded.identity.sessionHigh != admitted.id.sessionHigh
        || decoded.identity.generation != admitted.id.generation
        || decoded.identity.formatGeneration != admitted.id.formatGeneration
        || ! decoded.captureTimeValid || decoded.hasGap
        || decoded.rateHz != admitted.rateHz || decoded.clockDomain != admitted.clockDomain
        || decoded.layout != admitted.layout)
    {
        output.stop();
        return PostHelperAudioResult::rejected;
    }
    const bool accepted = output.productFrameAccepted(verified.epoch)
        ? output.input(packet, size, nowNs)
        : output.inputFirstApprovedProductFrame(verified.epoch, packet, size, nowNs);
    if (! accepted)
        output.stop();
    return accepted ? PostHelperAudioResult::forwarded : PostHelperAudioResult::rejected;
}
}

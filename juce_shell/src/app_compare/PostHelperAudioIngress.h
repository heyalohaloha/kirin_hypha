#pragma once

#include "AppCompareRefOutput.h"
#include "PostAppRateConverter.h"
#include "PostHelperPrivateHello.h"
#include "PostHelperRefCommands.h"

namespace hypha::app_compare
{
// late: a stall is being caught up; nothing was heard and no lease is renewed.
enum class PostHelperAudioResult { inactive, rejected, forwarded, late };

// Worker-owned only. "admitted" carries the selected source's independently
// approved format, not the incoming block's claims. The real receiver keeps
// its existing control, sequence, clock-age and continuity checks.
inline PostHelperAudioResult forwardAdmittedPostHelperAudio(
    RefOutput& output, PostHelperHello verified, const RefOutput::Format& admitted,
    PostHelperRefCommands::CaptureAdmission permission,
    const std::uint8_t* packet, std::size_t size, std::uint64_t nowNs,
    PostAppRateConverter* rate = nullptr) noexcept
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
    const auto stamp = output.beginIngress();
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
    // The checks above judged the helper's own packet at its admitted rate.
    // A converted stream is renumbered, so the receiver still checks each one.
    // A converter can emit multiple blocks. A later fresh submission
    // must not turn a receiver drop into a lease renewal for this packet.
    bool dropped = false;
    const auto forward = [&](const std::uint8_t* bytes, std::size_t length) noexcept
    {
        const bool submitted = output.productFrameAccepted(verified.epoch)
            ? output.input(bytes, length, nowNs, stamp)
            : output.inputFirstApprovedProductFrame(verified.epoch, bytes, length, nowNs, stamp);
        dropped |= submitted && output.lastInputWasLate();
        return submitted;
    };
    const bool convert = rate != nullptr && rate->converting();
    if (convert && rate->sourceRate() != admitted.rateHz)
    {
        output.stop();
        return PostHelperAudioResult::rejected;
    }
    const bool accepted = convert ? rate->push(decoded, nowNs, admitted.maximumAgeNs, stamp.choice, forward)
                                  : forward(packet, size);
    if (! accepted && convert && admitted.resumeAfterStall && rate->lateAfterStart())
    {
        rate->skipLate(decoded);
        return PostHelperAudioResult::late;
    }
    if (! accepted)
    {
        if (convert && rate->deadlineRejected()) output.expireFrame();
        else output.stop();
    }
    if (accepted && dropped) return PostHelperAudioResult::late;
    return accepted ? PostHelperAudioResult::forwarded : PostHelperAudioResult::rejected;
}
}

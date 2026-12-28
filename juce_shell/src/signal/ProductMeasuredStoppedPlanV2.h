#pragma once
#include "ProductStoppedPilotReceiveV2.h"
#include <array>
#include <cstdint>
#include <limits>

namespace hypha::signal_product::controller_plan
{
// A control-thread receipt from coherent native callback publications; not a
// source of samples, a configured driver buffer or permission to emit a probe.
inline constexpr std::size_t measuredStoppedBlocks = 8;
struct MeasuredStoppedBlockV2
{
    std::uint64_t firstRender {}, systemTimeNs {};
    std::uint32_t frames {};
    bool transportStopped {}, recordingOff {}, realtime {}, bypassOff {};
};
struct MeasuredStoppedSideV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t endpoint {}, prepare {}, clockEpoch {}, clockDomain {}, stoppedPosition {}, publishedAt {};
    std::uint32_t rate {}, process {};
    std::uint8_t channels {}, precision {}, wrapper {};
    std::size_t count {};
    bool post {};
    std::array<MeasuredStoppedBlockV2, measuredStoppedBlocks> blocks {};
};
// The ordered, independently quiet witness must bind these exact endpoints.
// This object is consumed only after the ordinary one-press, muted pilot path
// returned its captured samples. In particular it cannot arm the initial pilot.
struct MeasuredStoppedPairV2
{
    const MeasuredStoppedSideV2* pre {};
    const MeasuredStoppedSideV2* post {};
    std::uint64_t orderedPre {}, orderedPost {}, commonClockDomain {}, expectedPreEpoch {}, expectedPostEpoch {};
    std::uint64_t retainedCaptureId {}, pressedAt {};
};

inline bool measuredStoppedHost (StoppedPilotHost host,
                                 const proposal::MacPilotInstalledRouteV2* mac) noexcept
{
    using H = StoppedPilotHost;
    using M = proposal::MacPilotLaneV2;
    if (mac)
        return (host == H::studioMac && mac->lane == M::studioVst3)
            || (host == H::cubaseMac && mac->lane == M::cubaseVst3);
    return host == H::studioWin || host == H::cubaseWin || host == H::sonarWin;
}

inline bool sameMeasuredStoppedWindow (const MeasuredStoppedPairV2& pair, const StoppedNativeProof& witness,
                                       const proposal::PilotBindingV2& current, std::uint64_t now) noexcept
{
    constexpr std::uint64_t freshNs = 100000000;
    if (! pair.pre || ! pair.post || ! pair.orderedPre || ! pair.orderedPost
        || pair.orderedPre == pair.orderedPost || ! pair.commonClockDomain || ! pair.pressedAt
        || ! pair.expectedPreEpoch || ! pair.expectedPostEpoch
        || ! witness.knownStopped || ! witness.orderedNativePair || ! witness.independentlyQuiet
        || ! witness.completelyLoaded || ! current.complete() || ! witness.binding.same (current)
        || now < witness.observedAt || now >= witness.expiresAt || witness.observedAt < pair.pressedAt)
        return false;
    const auto& pre = *pair.pre;
    const auto& post = *pair.post;
    const auto liveSide = [&] (const auto& s, bool isPost, std::uint64_t endpoint, std::uint64_t prepare) {
        return s.endpoint == endpoint && s.post == isPost && s.prepare && s.prepare == prepare
            && s.binding.same (current) && s.clockEpoch == (isPost ? pair.expectedPostEpoch : pair.expectedPreEpoch)
            && s.clockDomain == pair.commonClockDomain
            && s.count == measuredStoppedBlocks && s.rate == witness.rate && s.rate >= 8000 && s.rate <= 384000
            && (s.channels == 1 || s.channels == 2) && (s.precision == 32 || s.precision == 64) && s.wrapper == 2
            && s.process && s.publishedAt >= witness.observedAt && s.publishedAt <= now
            && now - s.publishedAt < freshNs;
    };
    if (! liveSide (pre, false, pair.orderedPre, witness.prePrepare)
        || ! liveSide (post, true, pair.orderedPost, witness.postPrepare) || pre.process != post.process
        || pre.channels != post.channels || pre.precision != post.precision
        || pre.stoppedPosition != post.stoppedPosition)
        return false;

    const auto frames = pre.blocks.front().frames;
    const std::uint64_t oneSampleNs = (1000000000ull + witness.rate - 1) / witness.rate;
    if (! frames || frames > 4096) return false;
    const auto good = [frames] (const auto& block) {
        return block.frames == frames && block.systemTimeNs && block.transportStopped
            && block.recordingOff && block.realtime && block.bypassOff
            && block.firstRender <= std::numeric_limits<std::uint64_t>::max() - frames;
    };
    for (std::size_t i = 0; i < measuredStoppedBlocks; ++i)
    {
        const auto& a = pre.blocks[i];
        const auto& z = post.blocks[i];
        // The same native sample window is required on each side. Host
        // system time is checked only as a progress interval in this already
        // established domain; OS wake jitter and HAL never supply a block size.
        if (! good (a) || ! good (z) || a.firstRender != z.firstRender) return false;
        const auto distance = [] (std::uint64_t x, std::uint64_t y) { return x >= y ? x - y : y - x; };
        if (distance (a.systemTimeNs,z.systemTimeNs) > oneSampleNs) return false;
        if (i == 0) continue;
        const auto& lastA = pre.blocks[i - 1];
        const auto& lastZ = post.blocks[i - 1];
        if (a.firstRender != lastA.firstRender + frames || z.firstRender != lastZ.firstRender + frames
            || a.systemTimeNs <= lastA.systemTimeNs || z.systemTimeNs <= lastZ.systemTimeNs)
            return false;
        const auto dtA = a.systemTimeNs - lastA.systemTimeNs;
        const auto dtZ = z.systemTimeNs - lastZ.systemTimeNs;
        const auto expectedNs = (frames * 1000000000ull + witness.rate / 2) / witness.rate;
        if (distance (dtA,dtZ) > oneSampleNs || distance (dtA,expectedNs) > oneSampleNs
            || distance (dtZ,expectedNs) > oneSampleNs) return false;
    }
    return true;
}

// Stage selection only. The receiver validates same captured PCM, actual PRE
// write, downstream quiet, unique apertures, and original capture coordinates.
// No configured values, first output, start grant, file or Measure result.
inline StoppedPlanDecision reviewMeasuredStoppedPilot (StoppedPilotHost host, bool configuredV1,
    const proposal::PilotBindingV2& current, std::uint64_t now, const StoppedNativeProof* witness,
    const MeasuredStoppedPairV2& geometry, const StoppedPilotCaptureViewV2& data = {},
    const proposal::MacPilotInstalledRouteV2* mac = nullptr) noexcept
{
    using Lane = StoppedPlanLane;
    if (configuredV1) return {Lane::configuredV1,{}};
    if (! measuredStoppedHost (host,mac)) return {Lane::ineligible,{}};
    if ((mac && ! proposal::mayConfirmMacPilotOriginV2 (*mac))
        || ! witness || ! sameMeasuredStoppedWindow (geometry,*witness,current,now))
        return {Lane::waitForNative,{}};
    if (! geometry.retainedCaptureId || geometry.retainedCaptureId != data.retainedCaptureId
        || ! data.ownerCapture || data.ownerCapture->channels != geometry.pre->channels)
        return {Lane::waitForPilot,{}};
    return reviewReceivedStoppedPilot (host,false,current,now,witness,data,mac);
}
}

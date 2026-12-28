#pragma once
#include "MeasuredStoppedProcessingWindow.h"

namespace hypha::signal_product::isolated
{
// Proposal for message-thread handoff at the configured-buffer decision. No
// endpoint writer exists for this route in the base revision. Never substitute
// processingFrames into HostEvidence::buffer, or turn the result into quietness.
struct StoppedAlternateBinding {
    std::uint64_t process {}, route {}, pair {}, generation {}, prePrepare {}, postPrepare {};
    bool coherentNativeProvider {}, downstreamQuietAndMonitored {}, nativeQualification {};
    bool retainedClockAndTopology {};
    std::uint64_t currentPressToken {}; // positive and monotonic for this endpoint lifetime
};

enum class StoppedLane { configured, gather, nativePrerequisite, readyForPress, submitExactPair };
struct StoppedLaneDecision {
    StoppedLane lane {StoppedLane::nativePrerequisite};
    ObservedStoppedShaping geometry {};
};

class StoppedObservationHandoff {
public:
    StoppedLaneDecision choose(bool configuredBufferFresh, const StoppedAlternateBinding& live,
                              const StoppedProcessing* pre, const StoppedProcessing* post,
                              const MeasuredPairOffset* actualMarker, std::uint64_t now) noexcept {
        // A monotonic receipt cutoff only rejects old data; it does not prove
        // sample alignment or create a render position.
        if (configuredBufferFresh) {
            lose(now, live.currentPressToken);
            return {StoppedLane::configured,{}};
        }
        if (now < lastServiceNs)
            return {};
        lastServiceNs = now;
        if (!live.coherentNativeProvider || !live.retainedClockAndTopology || !live.process || !live.route
            || !live.pair || !live.generation || !live.prePrepare || !live.postPrepare) {
            lose(now, live.currentPressToken);
            return {};
        }
        if (!pre || !post || !actualMarker) {
            // A current provider can be gathering. Unknown provenance, a stale route or
            // a disappeared receive callback must not carry a ready block into this state.
            if (generation) lose(now, live.currentPressToken);
            else window.invalidate();
            return {StoppedLane::gather,{}};
        }
        const auto belongs = [&](const StoppedProcessing& b, std::uint64_t expectedPrepare) {
            return b.process==live.process && b.route==live.route && b.pair==live.pair
                && b.generation==live.generation && b.prepare==expectedPrepare;
        };
        if (!belongs(*pre,live.prePrepare) || !belongs(*post,live.postPrepare)) {
            lose(now, live.currentPressToken);
            return {};
        }
        if (generation && (live.generation!=generation || live.route!=route || live.pair!=pair))
            lose(now, live.currentPressToken);
        generation=live.generation; route=live.route; pair=live.pair;
        if (pre->ns <= lossFenceNs || post->ns <= lossFenceNs || actualMarker->observedNs <= lossFenceNs)
            return {StoppedLane::gather,{}};
        if (!window.push(*pre,*post,*actualMarker,now)) {
            // Broken/missing paired proof is not a candidate. Re-collect on the
            // next valid callback if the independently authorized route persists.
            lose(now, live.currentPressToken);
            return {};
        }
        const auto geometry=window.exactForNextPair(now);
        if (!geometry)
            return {StoppedLane::gather,{}};
        if (!live.nativeQualification || !live.downstreamQuietAndMonitored)
            return {StoppedLane::nativePrerequisite,{}};
        if (!live.currentPressToken)
            return {StoppedLane::readyForPress,geometry};
        if (live.currentPressToken <= lastConsumedPress)
            return {StoppedLane::gather,{}};
        lastConsumedPress=live.currentPressToken;
        // Reserved for a one-time checked offer; native caller still must validate
        // the first fresh next block with real observed quiet and existing action ID.
        return {StoppedLane::submitExactPair,geometry};
    }
private:
    void lose(std::uint64_t now, std::uint64_t press) noexcept {
        window.invalidate();
        generation=route=pair=0;
        if (now > lossFenceNs) lossFenceNs=now;
        // A previously pending press belongs to the retired evidence, not just a
        // consumed press. A later request must get a genuinely new native token.
        if (press > lastConsumedPress) lastConsumedPress=press;
    }
    MeasuredStoppedProcessingWindow window;
    std::uint64_t generation {}, route {}, pair {};
    std::uint64_t lossFenceNs {}, lastServiceNs {};
    std::uint64_t lastConsumedPress {}; // never cleared by a clock/route transition
};
}

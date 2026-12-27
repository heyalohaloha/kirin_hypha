#pragma once

#include "HyphaAppCompareReceiver.h"

namespace kirin::app_compare {
// The only destination eligible for E is a separate, verified monitor route.
// This gate returns a transient choice; it never mutates A or any destination
// and is not a proof that a particular DAW exposes a monitor-only insertion.
enum class Destination { monitor, recording, realtimeExport, offlineExport, unknown, diagnostic };
struct Sources {
    const float* a{};
    std::uint32_t frames{}, channels{};
};

template<std::size_t Slots>
const float* chooseMonitorSource(Receiver<Slots>& receiver,
                                 const typename Receiver<Slots>::OutputBlock& e, Sources source,
                                 Destination destination, wire::State state, std::uint64_t nowNs,
                                 bool explicitSelectE, bool routeOwnershipProven) noexcept {
    if (!source.a || destination != Destination::monitor || !explicitSelectE) return source.a;
    if (!routeOwnershipProven) {
        receiver.invalidate(Invalid::disconnected); // No automatic E after a route becomes unknown.
        return source.a;
    }
    if (state != wire::State::audioValid || e.frames != source.frames || e.channels != source.channels
        || !receiver.authorizeOutput(e, nowNs, true, true)) return source.a;
    return e.samples.data();
}
} // namespace kirin::app_compare

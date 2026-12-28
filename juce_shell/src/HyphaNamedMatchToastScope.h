#pragma once
#include "HyphaUnconfirmedTransportNotice.h"
#include "live_compare/MatchSignalNotice.h"
#include <cstdint>

namespace hypha::live_compare_ui
{
struct NamedMatchToastScope
{
    std::uint64_t generation {};
    std::uint32_t run {};
    live_compare::SignalHint hint = live_compare::SignalHint::unknown;
    bool detailStillCurrent = true;
    constexpr explicit operator bool() const noexcept { return generation && hint != live_compare::SignalHint::unknown; }
};
enum class NamedMatchToastView { generic, detailed, retire };
constexpr NamedMatchToastView namedMatchToastView (NamedMatchToastScope proof, bool sameNamedSession,
    std::uint64_t generation, std::uint32_t before, std::uint32_t after, DisplayTransport transport,
    bool timingPreparing = false) noexcept
{
    if (! proof) return NamedMatchToastView::generic;
    if (! sameNamedSession || proof.generation != generation || before != after || proof.run != after
        || transport == DisplayTransport::offline || timingPreparing) return NamedMatchToastView::retire;
    if (! proof.detailStillCurrent || transport != DisplayTransport::playing) return NamedMatchToastView::generic;
    return NamedMatchToastView::detailed;
}
}

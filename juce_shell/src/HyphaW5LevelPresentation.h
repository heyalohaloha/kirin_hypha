#pragma once
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_w5.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace hypha::observatory
{
// Display-only optional facts. Nothing here mutates the shared Observatory frame or its hold.
class W5LevelPresentation
{
public:
    bool set (const KirinObservatoryFrame& frame, const KirinW5LevelDelta* next, double now) noexcept
    {
        KirinW5LevelDelta replacement {};
        if (next && matches (*next, frame) && next->remaining_ms > 0
            && next->remaining_ms <= 1000 && (next->mask & 0xf0) == 0)
            replacement = *next;
        const auto samePoint = packet.mask && replacement.mask && matches (packet, frame)
            && comparisonIdentity == frame.comparison_identity && comparisonGeneration == frame.comparison_generation
            && packet.binding_revision == replacement.binding_revision && packet.post_ticket == replacement.post_ticket
            && packet.pre_generation == replacement.pre_generation
            && packet.pre_pdc_generation == replacement.pre_pdc_generation
            && packet.post_pdc_generation == replacement.post_pdc_generation;
        const bool changed = packet.mask != replacement.mask
            || (packet.mask && (!samePoint || now >= expires || differentNumbers (replacement)));
        const auto deadline = now + replacement.remaining_ms;
        expires = samePoint ? std::min (expires, deadline) : deadline;
        packet = replacement;
        comparisonIdentity = frame.comparison_identity;
        comparisonGeneration = frame.comparison_generation;
        return changed;
    }

    const KirinW5LevelDelta* current (const KirinObservatoryFrame& frame, double now) const noexcept
    {
        return packet.mask && now < expires && matches (packet, frame)
            && comparisonIdentity == frame.comparison_identity && comparisonGeneration == frame.comparison_generation
            ? &packet : nullptr;
    }

    static double choose (const KirinW5LevelDelta* proof, unsigned index, double old) noexcept
    {
        if (!proof) return old;
        return index < 4 && (proof->mask & (1u << index)) && std::isfinite (proof->values[index])
            ? proof->values[index] : std::numeric_limits<double>::quiet_NaN();
    }

private:
    bool differentNumbers (const KirinW5LevelDelta& next) const noexcept
    {
        for (unsigned i = 0; i < 4; ++i)
            if ((next.mask & (1u << i)) && std::abs (next.values[i] - packet.values[i]) > 0.0) return true;
        return false;
    }

    static bool matches (const KirinW5LevelDelta& facts, const KirinObservatoryFrame& frame) noexcept
    {
        return !frame.delta_available && !frame.meter_stalled && frame.signal_state == KIRIN_SIGNAL_STATE_ACTIVE
            && frame.meter.state == KIRIN_METER_SESSION_ACTIVE
            && facts.measurement_epoch == frame.meter.measurement_epoch && facts.meter_generation == frame.meter.generation
            && facts.observed_frames == frame.meter.observed_frames;
    }

    KirinW5LevelDelta packet {};
    double expires = 0.0;
    uint64_t comparisonIdentity = 0, comparisonGeneration = 0;
};
}

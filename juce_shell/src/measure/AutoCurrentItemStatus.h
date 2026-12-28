#pragma once
#include "AutoCurrentItemText.h"
#include <cmath>

namespace hypha::measure_face::current_item
{
// Existing ordinary observation only; this does not authorize an operation.
// expected must be independently read from the active POST in the same poll.
struct BodyKey
{
    std::uint64_t pair {}, plan {}, nativeRun {}, take {}, preparation {}, clock {};
    bool known() const noexcept { return pair && plan && nativeRun && take && preparation && clock; }
    bool operator== (const BodyKey& o) const noexcept
    {
        return pair == o.pair && plan == o.plan && nativeRun == o.nativeRun && take == o.take
            && preparation == o.preparation && clock == o.clock;
    }
};
struct Tone { double programHz {}; std::int16_t stimulusCentiDbfs {}; };
struct StatusInput
{
    Item item = Item::count;
    BodyKey native {};
    std::uint64_t list {}, stamp {};
    unsigned ordinal {};
    std::optional<Tone> tone;
};
enum class VisibleMode { autoMeasure, signal, sound, unknown };
struct ExpectedInput
{
    BodyKey native {};
    std::uint64_t list {}, stamp {};
    unsigned ordinal {};
    Phase phase = Phase::unknown;
    VisibleMode mode = VisibleMode::unknown;
};
struct VisibleItem
{
    const Name* name;
    std::optional<Tone> tone;
    Item item = Item::count;
};

// No last-good cache for an active line. The ordinary completed or saved
// result display is separate and remains visible under its own rules.
inline std::optional<VisibleItem> activeLine (const StatusInput& sample,
                                              const ExpectedInput& expected) noexcept
{
    if (expected.mode != VisibleMode::autoMeasure || ! expected.native.known() || ! (sample.native == expected.native)
        || ! expected.stamp || sample.stamp != expected.stamp)
        return {};
    const auto* name = currentName ({sample.item, sample.list, sample.native.take, sample.ordinal},
        expected.phase, expected.list, expected.native.take, expected.ordinal);
    if (! name || sample.item == Item::Safety || sample.item == Item::Cpu || sample.item == Item::Hardware)
        return {};
    auto tone = sample.tone;
    if (tone && ((sample.item != Item::Gain && sample.item != Item::Static)
        || ! std::isfinite (tone->programHz) || tone->programHz <= 0.
        || tone->stimulusCentiDbfs < -12000 || tone->stimulusCentiDbfs > 0))
        tone.reset();
    return VisibleItem {name, tone, sample.item};
}
}

#pragma once
#include "ProductSignalApi.h"
#include <atomic>
#include <array>
#include <vector>
namespace hypha::signal_product
{
// Observation belongs to another actual Hypha. No audio buffer, pointer or
// replayable receipt is exported from an instance; only interval facts.
class LeakWitness final
{
    std::atomic<Word> token {}, version {}, start {}, end {}, stamp {}, unsafeUntil {};
    std::atomic<Word> collision {};
    std::atomic_flag writer = ATOMIC_FLAG_INIT;
public:
    bool bind (Word serial) noexcept;
    void unbind (Word serial) noexcept;
    void observe (Word serial, const NativeBlockFacts&, WitnessObservation) noexcept;
    WitnessObservation current (Word serial, Word now) const noexcept;
    WitnessObservation observation (Word serial, Word from, Word until, Word now) const noexcept;
};
class WitnessBank final
{
    std::array<LeakWitness, 256> cells;
public:
    using Key = std::pair<std::uint32_t, Word>;
    struct Group
    {
        std::vector<Key> observed;
        bool master {};
    };
    static constexpr auto missing = UINT32_MAX;
    std::uint32_t install (Word serial) noexcept;
    void remove (Key) noexcept;
    void observe (Key, const NativeBlockFacts&, WitnessObservation) noexcept;
    WitnessObservation current (const Group&, Word now) const noexcept;
    WitnessObservation observation (const Group&, Word from, Word until, Word now) const noexcept;
};
}

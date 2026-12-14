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
    std::atomic<Word> collision {}, interval {};
    // Only accessed by the writer while holding writer; a change starts
    // a new interval even when numerical sample positions overlap.
    Word preparation {}, source {};
    std::int64_t stoppedAt {};
    std::atomic_flag writer = ATOMIC_FLAG_INIT;
public:
    bool bind (Word serial) noexcept;
    void unbind (Word serial) noexcept;
    void observe (Word serial, const NativeBlockFacts&, WitnessObservation) noexcept;
    Word epoch (Word serial) const noexcept;
    WitnessObservation current (Word serial, Word now) const noexcept;
    WitnessObservation observation (Word serial, Word from, Word until, Word now) const noexcept;
};
class WitnessBank final
{
    std::array<LeakWitness, 256> cells;
public:
    using Key = std::pair<std::uint32_t, Word>;
    using Epochs = std::array<Word, 256>;
    struct Group
    {
        std::vector<Key> observed;
        bool master {};
        Epochs epochs {}; // pinned by the registry only; a new interval cannot heal an old command
    };
    static constexpr auto missing = UINT32_MAX;
    std::uint32_t install (Word serial) noexcept;
    void remove (Key) noexcept;
    void observe (Key, const NativeBlockFacts&, WitnessObservation) noexcept;
    bool pin (Group&) const noexcept;
    WitnessObservation current (const Group&, Word now) const noexcept;
    WitnessObservation observation (const Group&, Word from, Word until, Word now) const noexcept;
};
}

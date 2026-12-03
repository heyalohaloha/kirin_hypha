#pragma once
#include <atomic>
#include <cstdint>

namespace hypha::live_compare
{
// The chain/delay is common. These callback identities and generations are role-local;
// none is valid merely because the same number appeared on the other role.
struct W5PdcStamp
{
    std::uint64_t chainA = 0, chainB = 0, generation = 0, epoch = 0, run = 0, serial = 0;
    std::uint32_t delay = 0;
    std::uint64_t control = 0;

    bool valid() const noexcept
    { return chainA && chainB && generation && epoch && run && serial && delay && control; }

    bool sameRole (const W5PdcStamp& b) const noexcept
    {
        return valid() && b.valid() && chainA == b.chainA && chainB == b.chainB && delay == b.delay
            && generation == b.generation && epoch == b.epoch && run == b.run && control == b.control;
    }
};

struct W5PdcPair
{
    W5PdcStamp pre, post;
    bool valid() const noexcept
    {
        return pre.valid() && post.valid() && pre.chainA == post.chainA && pre.chainB == post.chainB
            && pre.delay == post.delay;
    }
};

// Always read/written inside the owning TimingHeader sequence.
struct W5PdcStampWire
{
    void store (const W5PdcStamp& p) noexcept
    {
        a.store (p.chainA, std::memory_order_relaxed); b.store (p.chainB, std::memory_order_relaxed);
        generation.store (p.generation, std::memory_order_relaxed); epoch.store (p.epoch, std::memory_order_relaxed);
        run.store (p.run, std::memory_order_relaxed); serial.store (p.serial, std::memory_order_relaxed);
        delay.store (p.delay, std::memory_order_relaxed);
        control.store (p.control, std::memory_order_relaxed);
    }
    W5PdcStamp load() const noexcept
    {
        return { a.load (std::memory_order_relaxed), b.load (std::memory_order_relaxed),
            generation.load (std::memory_order_relaxed), epoch.load (std::memory_order_relaxed),
            run.load (std::memory_order_relaxed), serial.load (std::memory_order_relaxed),
            delay.load (std::memory_order_relaxed), control.load (std::memory_order_relaxed) };
    }
private:
    std::atomic<std::uint64_t> a { 0 }, b { 0 }, generation { 0 }, epoch { 0 }, run { 0 }, serial { 0 };
    std::atomic<std::uint32_t> delay { 0 };
    std::atomic<std::uint64_t> control { 0 };
};
}

#pragma once

#include "TapFormat.h"
#include "../../src/HyphaAppCompareWire.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

namespace hypha::app_compare::mac
{
// Single HAL producer, single sender. A busy Mac can hold the sender for far
// longer than one HAL period, so the queue spans a scheduling stall instead of
// ending the comparison. Storage is made before the tap opens; push() never
// allocates, locks or waits. A full queue is still refused, never overwritten.
// One slot per frame, including one-frame callbacks. The first slot of
// each callback carries the header. 96 kHz is the highest admitted rate.
template <std::uint32_t Slots = 131072>
class HelperCaptureQueue final
{
    static_assert(Slots > 1 && (Slots & (Slots - 1)) == 0);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
public:
    static constexpr std::uint32_t maxFrames = kirin::app_compare::wire::maxFrames;
    struct Block
    {
        std::array<float, maxFrames * 2u> pcm; // only the used frames are ever touched
        Format format {};
        std::uint32_t frames = 0;
        std::uint64_t ticks = 0;
    };
    struct Frame
    {
        float pcm[2];
        Format format;
        std::uint32_t frames;
        std::uint64_t ticks;
    };
    static constexpr std::uint32_t slots = Slots;
    static constexpr std::size_t allocation = sizeof(Frame) * Slots;
    static_assert(Slots >= 96000 * 7 / 10);

    // Called before a tap can exist, on the thread that owns the sender.
    bool prepare() noexcept
    {
        if (! blocks)
            blocks.reset(new (std::nothrow) Frame[Slots]);
        return blocks != nullptr;
    }

    // HAL thread only. False means nothing was written.
    bool push(Format format, const float* interleaved, std::uint32_t frames, std::uint64_t ticks) noexcept
    {
        const auto w = produced.load(std::memory_order_relaxed);
        if (! blocks || interleaved == nullptr || frames == 0 || frames > maxFrames
            || !supported(format) || ticks == 0
            || w - consumed.load(std::memory_order_acquire) > Slots - frames)
            return false;
        auto& item = blocks[w % Slots];
        item.format = format;
        item.frames = frames;
        item.ticks = ticks;
        for (std::uint32_t i = 0; i < frames; ++i)
            std::memcpy(blocks[(w+i) % Slots].pcm, interleaved + i * format.channels, format.channels * sizeof(float));
        produced.store(w + frames, std::memory_order_release);
        return true;
    }

    // Sender only.
    const Block* front() noexcept
    {
        const auto r = consumed.load(std::memory_order_relaxed);
        if (!blocks || r == produced.load(std::memory_order_acquire)) return nullptr;
        const auto& item = blocks[r % Slots];
        scratch.frames = item.frames;
        scratch.format = item.format;
        scratch.ticks = item.ticks;
        for (std::uint32_t i = 0; i < item.frames; ++i)
            std::memcpy(scratch.pcm.data() + i * item.format.channels, blocks[(r+i) % Slots].pcm,
                        item.format.channels * sizeof(float));
        return &scratch;
    }
    void pop() noexcept
    {
        const auto r = consumed.load(std::memory_order_relaxed);
        if (! blocks || r == produced.load(std::memory_order_acquire)) return;
        const auto frames = blocks[r % Slots].frames;
        for (std::uint32_t i = 0; i < frames; ++i)
        {
            volatile float* pcm = blocks[(r+i) % Slots].pcm;
            pcm[0] = 0.f;
            pcm[1] = 0.f;
        }
        clear(scratch);
        consumed.store(r + frames, std::memory_order_release);
    }
    bool hasCaptured() const noexcept { return produced.load(std::memory_order_acquire) != 0; }

    // Only after the callback is fenced: no captured sound outlives its tap.
    void clearQuiescent() noexcept
    {
        while (front() != nullptr) pop();
    }

private:
    static void clear(Block& item) noexcept
    {
        volatile float* pcm = item.pcm.data();
        const auto used = std::min<std::size_t>(static_cast<std::size_t>(item.frames) * 2u, item.pcm.size());
        for (std::size_t i = 0; i < used; ++i)
            pcm[i] = 0.0f;
        item.format = {};
        item.frames = 0;
        item.ticks = 0;
    }

    Block scratch;
    std::unique_ptr<Frame[]> blocks;
    std::atomic<std::uint32_t> produced {0}, consumed {0};
};
}

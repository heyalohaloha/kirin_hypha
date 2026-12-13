#pragma once

#include "AppCompareRefBlockReader.h"

namespace hypha::app_compare
{
// One comparison, one callback writer and one measurement reader. Each slot
// contains A before any output change and exactly as many verified E frames.
class PostAppMatchQueue final
{
public:
    static constexpr unsigned capacity = 16;
    struct Block
    {
        std::array<float, 2 * RefBlockReader::maxFrames> a {}, e {};
        int frames = 0, channels = 0, rate = 0;
    };

    ~PostAppMatchQueue()
    {
        for (auto& block : blocks) clear(block);
    }

    // Only after RefBlockReader has assembled and validated this entire block.
    void copy(float* const* input, const RefBlockReader& app, int frames, int channels, int rate) noexcept
    {
        const auto next = written.load(std::memory_order_relaxed);
        if (frames <= 0 || frames > RefBlockReader::maxFrames || channels < 1 || channels > 2
            || next - consumed.load(std::memory_order_acquire) >= capacity)
        {
            lost.store(true, std::memory_order_release);
            return;
        }
        auto& block = blocks[next % capacity];
        block.frames = frames;
        block.channels = channels;
        block.rate = rate;
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto index = i * channels + ch;
                block.a[static_cast<std::size_t>(index)] = input[ch][i];
                block.e[static_cast<std::size_t>(index)] = app.sample(index);
            }
        written.store(next + 1, std::memory_order_release);
    }

    bool overflow() const noexcept { return lost.load(std::memory_order_acquire); }

    // Worker only. Wipe each pair before giving the slot back to the callback.
    template<class Consumer>
    void consume(Consumer consumeBlock)
    {
        auto at = consumed.load(std::memory_order_relaxed);
        const auto end = written.load(std::memory_order_acquire);
        while (at != end)
        {
            auto& block = blocks[at % capacity];
            consumeBlock(block);
            clear(block);
            consumed.store(++at, std::memory_order_release);
        }
    }

private:
    static void clear(Block& block) noexcept
    {
        volatile float* a = block.a.data();
        volatile float* e = block.e.data();
        for (int i = 0; i < block.frames * block.channels; ++i)
            { a[i] = 0.0f; e[i] = 0.0f; }
        block.frames = 0;
    }

    static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    std::array<Block, capacity> blocks {};
    std::atomic<unsigned> written {0}, consumed {0};
    std::atomic<bool> lost {false};
};
}

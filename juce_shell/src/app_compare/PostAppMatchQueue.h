#pragma once

#include "AppCompareRefBlockReader.h"

namespace hypha::app_compare
{
// One comparison, one callback writer and one measurement reader. Each entry
// contains A before any output change and exactly as many verified E frames.
// The room is counted in sound, not callbacks: 131072 frames are 1.3 s at
// 96 kHz whatever the host block, so a held-up worker does not end the match.
class PostAppMatchQueue final
{
public:
    static constexpr unsigned capacity = 4096; // callbacks: 1.3 s of 32-frame blocks at 96 kHz
    static constexpr unsigned ringFrames = 131072;
    struct Block
    {
        std::array<float, 2 * RefBlockReader::maxFrames> a {}, e {};
        int frames = 0, channels = 0, rate = 0;
        unsigned press = 0; // the rematch it was kept for (ExistingMatchTurn::View::pairOf), 0: the first match
    };

    ~PostAppMatchQueue()
    {
        clear(scratch);
        wipe(0, ringFrames);
    }

    // Only after RefBlockReader has assembled and validated this entire block.
    // required: a first match is made from every block. Beside a match that already plays, a block that finds no room
    // is left out: a held-up worker must not end what is being heard.
    void copy(float* const* input, const RefBlockReader& app, int frames, int channels, int rate,
              unsigned press = 0, bool required = true) noexcept
    {
        const auto next = written.load(std::memory_order_relaxed);
        const auto start = writtenFrames.load(std::memory_order_relaxed);
        if (frames <= 0 || frames > RefBlockReader::maxFrames || channels < 1 || channels > 2
            || next - consumed.load(std::memory_order_acquire) >= capacity
            || start - consumedFrames.load(std::memory_order_acquire) + static_cast<unsigned>(frames) > ringFrames)
        {
            if (required) lost.store(true, std::memory_order_release);
            return;
        }
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto slot = static_cast<std::size_t>((start + static_cast<unsigned>(i)) % ringFrames) * 2u
                    + static_cast<std::size_t>(ch);
                a[slot] = input[ch][i];
                e[slot] = app.sample(i * channels + ch);
            }
        entries[next % capacity] = {start, frames, channels, rate, press};
        writtenFrames.store(start + static_cast<unsigned>(frames), std::memory_order_relaxed);
        written.store(next + 1, std::memory_order_release);
    }

    bool overflow() const noexcept { return lost.load(std::memory_order_acquire); }
    // Worker. A block found no room since the last look: what was measured before it does not go on after it. Nor do
    // the blocks still here, which may be from before that gap: they are wiped unheard.
    bool takeOverflow() noexcept
    {
        if (! lost.exchange(false, std::memory_order_acq_rel)) return false;
        unheardUntil = written.load(std::memory_order_acquire);
        behindGap = true;
        return true;
    }

    // Worker only. Wipe each pair before giving the room back to the callback.
    template<class Consumer>
    void consume(Consumer consumeBlock)
    {
        for (const auto end = written.load(std::memory_order_acquire); consumed.load(std::memory_order_relaxed) != end;)
            (void) consumeOne(consumeBlock);
    }

private:
    template<class Consumer>
    bool consumeOne(Consumer&& consumeBlock)
    {
        const auto at = consumed.load(std::memory_order_relaxed);
        if (at == written.load(std::memory_order_acquire)) return false;
        const auto entry = entries[at % capacity];
        scratch.frames = entry.frames;
        scratch.channels = entry.channels;
        scratch.rate = entry.rate;
        scratch.press = entry.press;
        for (int i = 0; i < entry.frames; ++i)
            for (int ch = 0; ch < entry.channels; ++ch)
            {
                const auto slot = static_cast<std::size_t>((entry.start + static_cast<unsigned>(i)) % ringFrames) * 2u
                    + static_cast<std::size_t>(ch);
                const auto index = static_cast<std::size_t>(i * entry.channels + ch);
                scratch.a[index] = a[slot];
                scratch.e[index] = e[slot];
            }
        if (behindGap && at == unheardUntil) behindGap = false; // taken in order, so this one is always met
        if (! behindGap) consumeBlock(static_cast<const Block&>(scratch));
        clear(scratch);
        wipe(entry.start, static_cast<unsigned>(entry.frames));
        consumedFrames.store(entry.start + static_cast<unsigned>(entry.frames), std::memory_order_release);
        consumed.store(at + 1, std::memory_order_release);
        return true;
    }

    struct Entry { unsigned start; int frames, channels, rate; unsigned press; };

    static void clear(Block& block) noexcept
    {
        volatile float* x = block.a.data();
        volatile float* y = block.e.data();
        for (int i = 0; i < block.frames * block.channels; ++i)
            { x[i] = 0.0f; y[i] = 0.0f; }
        block.frames = 0;
    }
    void wipe(unsigned start, unsigned frames) noexcept
    {
        volatile float* x = a.data();
        volatile float* y = e.data();
        for (unsigned i = 0; i < frames; ++i)
            for (unsigned ch = 0; ch < 2; ++ch)
            {
                const auto slot = static_cast<std::size_t>((start + i) % ringFrames) * 2u + ch;
                x[slot] = 0.0f; y[slot] = 0.0f;
            }
    }

    static_assert(ringFrames % 2 == 0 && (ringFrames & (ringFrames - 1)) == 0 && (capacity & (capacity - 1)) == 0);
    static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    std::array<float, 2 * ringFrames> a {}, e {};
    std::array<Entry, capacity> entries {};
    Block scratch; // worker's copy of one callback
    unsigned unheardUntil = 0; // worker only: while behindGap, blocks before this one are from before it
    bool behindGap = false;
    std::atomic<unsigned> written {0}, consumed {0}, writtenFrames {0}, consumedFrames {0};
    std::atomic<bool> lost {false};
};
}

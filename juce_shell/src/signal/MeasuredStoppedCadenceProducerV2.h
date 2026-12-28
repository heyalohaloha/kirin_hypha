#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace hypha::signal_product
{
// One render writer. Atomics let the existing passive revision guard bracket
// raw values on its non-audio reader. This never claims route, pairing, press,
// quiet, gain, permissions, a configured buffer or first-write authority.
class MeasuredStoppedCadenceProducerV2
{
public:
    static constexpr std::size_t count = 8;
    struct NativeBlock
    {
        std::uint64_t first {}, hostNs {}, arrivedNs {};
        std::uint32_t frames {};
    };
    using Window = std::array<NativeBlock, count>;

    void record (NativeBlock b, bool validRealtimeStopped, bool contiguous) noexcept
    {
        if (! validRealtimeStopped || ! b.hostNs || ! b.arrivedNs || ! b.frames || b.frames > 4096
            || b.first > std::numeric_limits<std::uint64_t>::max() - b.frames)
        {
            if (filled) { filled = cursor = 0; publishedCount.store (0); }
            return;
        }
        if (! contiguous || ! filled || b.hostNs <= lastHost || b.arrivedNs <= lastArrival
            || lastEnd != b.first || lastFrames != b.frames)
            filled = cursor = 0;
        auto& slot = rows[cursor];
        slot.first.store (b.first);
        slot.hostNs.store (b.hostNs);
        slot.arrivedNs.store (b.arrivedNs);
        slot.frames.store (b.frames);
        cursor = (cursor + 1) % count;
        if (filled < count) ++filled;
        lastHost = b.hostNs;
        lastArrival = b.arrivedNs;
        lastEnd = b.first + b.frames;
        lastFrames = b.frames;
        publishedCursor.store (cursor);
        publishedCount.store (filled);
    }

    // Cheap control-side rejection only. A positive is never evidence, and
    // its full revision, shape, chronology and timing must still be checked.
    bool mightHaveFreshWindow (std::uint64_t now) const noexcept
    {
        if (publishedCount.load() != count) return false;
        const auto begin = publishedCursor.load();
        if (begin >= count) return false;
        const auto latest = rows[(begin + count - 1) % count].arrivedNs.load();
        return latest && now >= latest && now - latest < freshnessNs;
    }

    // The caller must verify that its passive revision remained the same
    // even number across the whole read. A mixed publication is no receipt.
    bool copyUnderPassiveRevision (std::uint64_t now, Window& out) const noexcept
    {
        if (publishedCount.load() != count) return false;
        const auto begin = publishedCursor.load();
        if (begin >= count) return false;
        Window copy{};
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& slot = rows[(begin + i) % count];
            copy[i] = {slot.first.load(),slot.hostNs.load(),slot.arrivedNs.load(),
                       static_cast<std::uint32_t> (slot.frames.load())};
            const auto& b = copy[i];
            if (! b.hostNs || ! b.arrivedNs || b.arrivedNs > now || ! b.frames || b.frames > 4096
                || b.first > std::numeric_limits<std::uint64_t>::max()-b.frames)
                return false;
            if (i && (copy[i-1].hostNs >= b.hostNs || copy[i-1].arrivedNs >= b.arrivedNs
                || copy[i-1].first + copy[i-1].frames != b.first || copy[i-1].frames != b.frames))
                return false;
        }
        if (now - copy.back().arrivedNs >= freshnessNs) return false;
        out=copy;
        return true;
    }

private:
    static constexpr std::uint64_t freshnessNs = 100000000;
    using Atom=std::atomic<std::uint64_t>;
    static_assert (Atom::is_always_lock_free);
    struct Slot { Atom first {}, hostNs {}, arrivedNs {}, frames {}; };
    std::array<Slot,count> rows;
    Atom publishedCount {}, publishedCursor {};
    // Writer-local cursor and progression; never read by the timer.
    std::size_t cursor {},filled {};
    std::uint64_t lastEnd {},lastHost {},lastArrival {};
    std::uint32_t lastFrames {};
};
}

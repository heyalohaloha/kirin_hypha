#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace hypha::signal_measure::native_receipts
{
// Fixed native receipt bridge for a previously prepared pair. Not a host
// qualification, worker command, UI approval, or outside silence observation.
enum class Producer : std::uint32_t { pre = 1, post = 2 };
enum class Event : std::uint32_t { preWrote = 1, postClear = 2 };

struct Receipt final
{
    std::uint64_t plan = 0, preparation = 0, pair = 0;
    std::uint64_t run = 0, clock = 0, epoch = 0, tickNanos = 0;
    std::int64_t position = 0;
    std::uint32_t frames = 0, written = 0;
    Event event = Event::preWrote;

    bool exact (Producer side) const noexcept
    {
        if (plan == 0 || preparation == 0 || pair == 0 || run == 0 || clock == 0 || epoch == 0
            || tickNanos == 0 || position < 0 || frames == 0 || frames > 4096
            || position > std::numeric_limits<std::int64_t>::max() - frames)
            return false;
        return side == Producer::pre ? event == Event::preWrote && written > 0 && written <= frames
                                     : side == Producer::post && event == Event::postClear && written == 0;
    }
};

struct Binding final
{
    std::uint64_t plan = 0, preparation = 0, pair = 0, run = 0, clock = 0, epoch = 0;
    bool includes (const Receipt& value) const noexcept
    {
        return value.plan == plan && value.preparation == preparation && value.pair == pair
            && value.run == run && value.clock == clock && value.epoch == epoch;
    }
};

// One RT writer and one reader per role, allocated and pre-touched off RT.
// Payloads contain no pointers to plug-in objects or to Rust allocations.
// A gap poisons this lifetime; neither side may treat a partial receipt as
// permission to generate samples. Closing does not itself prove a quiet tail.
class Queue final
{
    static constexpr std::uint32_t capacity = 64;
    std::array<Receipt, capacity> values {};
    std::atomic<std::uint32_t> published { 0 }, consumed { 0 }, closed { 0 };
public:
    bool put (const Receipt& value, const Binding& binding, Producer producer) noexcept
    {
        if (isClosed()) return false;
        if (! binding.includes (value) || ! value.exact (producer))
        { close(); return false; }
        const auto end = published.load (std::memory_order_relaxed);
        if (end - consumed.load (std::memory_order_acquire) >= capacity)
        { close(); return false; }
        values[end % capacity] = value;
        published.store (end + 1, std::memory_order_release);
        return ! isClosed();
    }

    bool take (Receipt& value, const Binding& binding, Producer producer) noexcept
    {
        if (isClosed()) return false;
        const auto start = consumed.load (std::memory_order_relaxed);
        if (published.load (std::memory_order_acquire) == start) return false;
        const auto found = values[start % capacity];
        consumed.store (start + 1, std::memory_order_release);
        if (! binding.includes (found) || ! found.exact (producer))
        { close(); return false; }
        if (isClosed()) return false;
        value = found;
        return true;
    }
    bool isClosed() const noexcept { return closed.load (std::memory_order_acquire) != 0; }
    void close() noexcept { closed.store (1, std::memory_order_release); }
};

static_assert (std::is_trivially_copyable_v<Receipt> && std::is_standard_layout_v<Receipt>);
static_assert (std::is_standard_layout_v<Queue> && std::atomic<std::uint32_t>::is_always_lock_free);
}

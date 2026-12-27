#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>

namespace hypha::signal_measure::native_receipts
{
// Fixed native receipt bridge for a previously prepared pair. Not a host
// qualification, worker command, UI approval, or outside silence observation.
enum class Producer : std::uint32_t { pre = 1, post = 2 };
enum class Event : std::uint32_t { preWrote = 1, postClear = 2, postCaptured = 4, postClearAndCaptured = 6 };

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
                                     : side == Producer::post && written == 0
                                         && (event == Event::postClear || event == Event::postCaptured
                                             || event == Event::postClearAndCaptured);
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
    // One entry per host block. The reader is an ordinary thread that a busy
    // machine may hold back: 64 were 85 ms at 64 samples, 1024 are 1.4 s.
    static constexpr std::uint32_t capacity = 1024;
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

// The non-RT paired preparation allocates this envelope once, then maps
// the same bytes locally into each module. Nonces identify roles, not apps
// or physical clocks. A second writer or a different run cannot join it.
class Exchange final
{
public:
    Exchange (std::uint32_t process, Binding exact) noexcept
        : version(1), bytes(sizeof(Exchange)), processId(process), binding(exact) {}

    bool matches (std::uint32_t process, const Binding& exact) const noexcept
    {
        return signature == expectedSignature && version == 1 && bytes == sizeof(Exchange)
            && process != 0 && processId == process
            && binding.plan == exact.plan && binding.preparation == exact.preparation
            && binding.pair == exact.pair && binding.run == exact.run
            && binding.clock == exact.clock && binding.epoch == exact.epoch
            && binding.plan != 0 && binding.preparation != 0 && binding.pair != 0
            && binding.run != 0 && binding.clock != 0 && binding.epoch != 0;
    }

    bool claim (Producer side, std::uint64_t nonce, std::uint32_t process, const Binding& exact) noexcept
    {
        auto* stamp = writerStamp (side);
        if (stamp == nullptr || nonce == 0 || ! matches (process, exact) || closed()) return false;
        std::uint64_t vacant = 0;
        return stamp->compare_exchange_strong (vacant, nonce, std::memory_order_acq_rel) && ! closed();
    }

    bool current (Producer side, std::uint64_t nonce) noexcept
    {
        const auto* stamp = writerStamp (side);
        return stamp != nullptr && nonce != 0 && ! closed()
            && stamp->load (std::memory_order_acquire) == nonce
            && preWriter.load (std::memory_order_acquire) != 0
            && postWriter.load (std::memory_order_acquire) != 0;
    }

    bool currentBinding (Producer side, std::uint64_t nonce, const Binding& exact) noexcept
    {
        return binding.plan == exact.plan && binding.preparation == exact.preparation
            && binding.pair == exact.pair && binding.run == exact.run
            && binding.clock == exact.clock && binding.epoch == exact.epoch
            && current (side, nonce);
    }

    bool publish (Producer side, std::uint64_t nonce, const Receipt& receipt) noexcept
    {
        if (! current (side, nonce)) return false;
        return queue (side).put (receipt, binding, side) && current (side, nonce);
    }

    bool receivePeer (Producer self, std::uint64_t nonce, Receipt& receipt) noexcept
    {
        if (! current (self, nonce)) return false;
        const auto peer = self == Producer::pre ? Producer::post : Producer::pre;
        Receipt value;
        if (! queue (peer).take (value, binding, peer) || ! current (self, nonce)) return false;
        receipt = value;
        return true;
    }

    void revoke (Producer side, std::uint64_t nonce) noexcept
    {
        const auto* stamp = writerStamp (side);
        if (stamp != nullptr && nonce != 0 && stamp->load (std::memory_order_acquire) == nonce)
        { pre.close(); post.close(); }
    }

private:
    static constexpr std::uint64_t expectedSignature = 0x4b485349474e5231ULL; // KHSIGNR1
    std::uint64_t signature = expectedSignature;
    std::uint32_t version, bytes, processId;
    Binding binding;
    std::atomic<std::uint64_t> preWriter { 0 }, postWriter { 0 };
    Queue pre, post;

    bool closed() const noexcept { return pre.isClosed() || post.isClosed(); }
    Queue& queue (Producer side) noexcept { return side == Producer::pre ? pre : post; }
    std::atomic<std::uint64_t>* writerStamp (Producer side) noexcept
    {
        return side == Producer::pre ? &preWriter : side == Producer::post ? &postWriter : nullptr;
    }
};

// Role-local consumer on its one control thread. A reordered callback or a
// missing portion of the native render timeline cannot renew a prior receipt.
class Cursor final
{
public:
    enum class Read { unavailable, observation, discontinuity };
    Read next (Exchange& exchange, Producer self, std::uint64_t nonce, Receipt& out) noexcept
    {
        Receipt value;
        if (! exchange.receivePeer (self, nonce, value)) return Read::unavailable;
        if (havePrevious && (value.tickNanos <= lastTick || value.position != expectedPosition))
        {
            exchange.revoke (self, nonce);
            return Read::discontinuity;
        }
        havePrevious = true;
        lastTick = value.tickNanos;
        expectedPosition = value.position + value.frames; // already range-checked by the exchange
        out = value;
        return Read::observation;
    }

private:
    bool havePrevious = false;
    std::uint64_t lastTick = 0;
    std::int64_t expectedPosition = 0;
};

// The platform coordinator owns the authenticated mapping. Only its creator
// calls initialize on new, unpublished bytes. A peer uses attach only after
// that same coordinator publishes the fully constructed region off RT.
inline bool regionFits (const std::shared_ptr<void>& region, std::size_t bytes) noexcept
{
    return region && bytes >= sizeof(Exchange)
        && reinterpret_cast<std::uintptr_t> (region.get()) % alignof(Exchange) == 0;
}

inline std::shared_ptr<Exchange> initialize (std::shared_ptr<void> newRegion, std::size_t bytes,
                                            std::uint32_t process, const Binding& binding) noexcept
{
    if (! regionFits (newRegion, bytes)) return {};
    auto* value = ::new (newRegion.get()) Exchange (process, binding);
    if (! value->matches (process, binding)) return {};
    return std::shared_ptr<Exchange> (newRegion, value);
}

inline std::shared_ptr<Exchange> attach (std::shared_ptr<void> publishedRegion, std::size_t bytes,
                                        std::uint32_t process, const Binding& binding) noexcept
{
    if (! regionFits (publishedRegion, bytes)) return {};
    auto* value = std::launder (static_cast<Exchange*> (publishedRegion.get()));
    if (! value->matches (process, binding)) return {};
    return std::shared_ptr<Exchange> (publishedRegion, value);
}

static_assert (std::is_standard_layout_v<Exchange> && std::atomic<std::uint64_t>::is_always_lock_free);
static_assert (std::is_trivially_copyable_v<Receipt> && std::is_standard_layout_v<Receipt>);
static_assert (std::is_standard_layout_v<Queue> && std::atomic<std::uint32_t>::is_always_lock_free);
}

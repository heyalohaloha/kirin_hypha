#pragma once

#include <atomic>
#include <cassert>
#include <memory>
#include <utility>

namespace hypha::local_blind
{
// One non-RT owner publishes one preallocated payload to one Audio Thread reader. The owner
// removes the realtime pointer before retirement and releases storage only after all readers exit.
template <typename Payload>
class RtPublicationSlot final
{
public:
    ~RtPublicationSlot()
    {
        // The host must quiesce the audio callback before destroying the containing processor.
        assert (readers.load (std::memory_order_seq_cst) == 0);
    }

    bool publish (std::unique_ptr<Payload> payload) noexcept
    {
        collect();
        if (owned || retired || ! payload)
            return false;
        owned = std::move (payload);
        current.store (owned.get(), std::memory_order_seq_cst);
        return true;
    }

    template <typename Operation>
    bool withRealtime (Operation&& operation) noexcept
    {
        if (current.load (std::memory_order_seq_cst) == nullptr)
            return false;
        readers.fetch_add (1, std::memory_order_seq_cst);
        auto* payload = current.load (std::memory_order_seq_cst);
        if (payload != nullptr)
            std::forward<Operation> (operation) (*payload);
        readers.fetch_sub (1, std::memory_order_seq_cst);
        return payload != nullptr;
    }

    // Non-realtime readers may run analysis that allocates; always drop the counted
    // read even if the operation exits exceptionally. Retirement uses the same counter.
    template <typename Operation>
    bool withControlReader (Operation&& operation)
    {
        readers.fetch_add (1, std::memory_order_seq_cst);
        struct Release { std::atomic<unsigned int>& count; ~Release() { count.fetch_sub (1, std::memory_order_seq_cst); } } release {readers};
        auto* payload = current.load (std::memory_order_seq_cst);
        if (payload == nullptr) return false;
        std::forward<Operation> (operation) (*payload);
        return true;
    }

    // A non-RT token never converts to a raw pointer. It drops the count before
    // the caller may collect that publication; early returns are safe.
    class ControlBorrow
    {
    public:
        ControlBorrow() = default;
        ControlBorrow (const ControlBorrow&) = delete;
        ControlBorrow& operator= (const ControlBorrow&) = delete;
        ControlBorrow (ControlBorrow&& other) noexcept
            : owner (std::exchange (other.owner, nullptr)), payload (std::exchange (other.payload, nullptr)) {}
        ~ControlBorrow() { reset(); }
        void reset() noexcept
        {
            if (owner != nullptr) owner->readers.fetch_sub (1, std::memory_order_seq_cst);
            owner = nullptr;
            payload = nullptr;
        }
        explicit operator bool() const noexcept { return payload != nullptr; }
        bool operator==(std::nullptr_t) const noexcept { return payload == nullptr; }
        bool operator!=(std::nullptr_t) const noexcept { return payload != nullptr; }
        Payload* operator->() const & noexcept { return payload; }
        Payload* operator->() const && = delete;
    private:
        friend class RtPublicationSlot<Payload>;
        explicit ControlBorrow (RtPublicationSlot& slot) noexcept
        {
            slot.readers.fetch_add (1, std::memory_order_seq_cst);
            payload = slot.current.load (std::memory_order_seq_cst);
            if (payload != nullptr) owner = &slot;
            else slot.readers.fetch_sub (1, std::memory_order_seq_cst);
        }
        RtPublicationSlot* owner = nullptr;
        Payload* payload = nullptr;
    };

    ControlBorrow borrowControl() noexcept { return ControlBorrow (*this); }

    Payload* control() noexcept { return owned.get(); }
    const Payload* control() const noexcept { return owned.get(); }
    bool hasPublishedRealtime() const noexcept
    {
        return current.load (std::memory_order_seq_cst) != nullptr;
    }

    bool withdraw() noexcept
    {
        current.store (nullptr, std::memory_order_seq_cst);
        return readers.load (std::memory_order_seq_cst) == 0;
    }

    // Publication refuses to give us a new owner until retired storage is gone.
    // The caller may postpone collection, and therefore the mapped destructor.
    bool retire (bool collectNow = true) noexcept
    {
        if (! owned)
            return false;
        assert (! retired);
        current.store (nullptr, std::memory_order_seq_cst);
        retired = std::move (owned);
        if (collectNow) collect();
        return true;
    }

    bool collect() noexcept
    {
        if (readers.load (std::memory_order_seq_cst) != 0)
            return false;
        retired.reset();
        return true;
    }

    Payload* retiredControl() noexcept { return retired.get(); }
    std::unique_ptr<Payload> takeRetired() noexcept
    {
        if (readers.load (std::memory_order_seq_cst) != 0) return {};
        return std::move (retired);
    }
    bool hasStorage() const noexcept { return owned != nullptr || retired != nullptr; }

private:
    std::unique_ptr<Payload> owned, retired;
    std::atomic<Payload*> current { nullptr };
    std::atomic<unsigned int> readers { 0 };
    static_assert (std::atomic<Payload*>::is_always_lock_free);
    static_assert (std::atomic<unsigned int>::is_always_lock_free);
};
}

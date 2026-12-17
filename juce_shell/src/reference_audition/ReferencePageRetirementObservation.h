#pragma once
#include <atomic>
#include <cstdint>
#include <limits>

namespace hypha::reference_audition
{
// Observation only. The working thread owns all requests and activations; the
// serial render callback only acknowledges. Nothing here retires a bank.
class PageRetirementObservation final
{
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
public:
    struct Ticket
    {
        std::uint64_t serial = 0, slot = 0, openGeneration = 0, activation = 0;
        bool operator== (const Ticket& other) const noexcept
        {
            return serial == other.serial && slot == other.slot && openGeneration == other.openGeneration
                && activation == other.activation;
        }
    };

    // Odd covers the existing active pointer store. Even generations are never
    // reused, including a later activation of the same bank at the same address.
    std::uint64_t beginActivation() noexcept
    {
        constexpr auto end = std::numeric_limits<std::uint64_t>::max();
        const auto current = activation.load();
        const auto writing = current >= end - 1 ? end : current + 1;
        activation.store (writing);
        return writing;
    }

    void finishActivation (std::uint64_t writing) noexcept
    {
        if (writing != std::numeric_limits<std::uint64_t>::max())
            activation.store (writing + 1);
    }

    std::uint64_t activationStamp() const noexcept { return activation.load(); }

    Ticket request (std::uint64_t slot, std::uint64_t openGeneration) noexcept
    {
        const auto current = activation.load();
        if ((current & 1u) != 0 || (slot != 1 && slot != 2) || openGeneration == 0
            || nextSerial == std::numeric_limits<std::uint64_t>::max())
            return {};
        const Ticket ticket {++nextSerial, slot, openGeneration, current};
        // Publish one coherent tuple. All armed fields and both serial reads
        // are seq_cst, so a later request cannot be mixed into an earlier one.
        requestedSerial.store (0);
        requestedSlot.store (slot);
        requestedOpenGeneration.store (openGeneration);
        requestedActivation.store (current);
        requestedSerial.store (ticket.serial);
        return ticket;
    }

    Ticket pendingAtCallbackExit() const noexcept
    {
        // Dormant path, before any retirement request, is a single relaxed read.
        if (requestedSerial.load (std::memory_order_relaxed) == 0) return {};
        const auto ticket = published();
        if (ticket.serial == 0 || observedSerial.load (std::memory_order_relaxed) == ticket.serial
            || activation.load() != ticket.activation)
            return {};
        return ticket;
    }

    void acknowledgeFromCallback (const Ticket& ticket) noexcept
    {
        if (ticket.serial != 0 && published() == ticket && activation.load() == ticket.activation)
            observedSerial.store (ticket.serial, std::memory_order_release);
    }

    bool observed (const Ticket& ticket) const noexcept
    {
        return ticket.serial != 0 && observedSerial.load (std::memory_order_acquire) == ticket.serial
            && published() == ticket && activation.load() == ticket.activation;
    }

private:
    Ticket published() const noexcept
    {
        const auto serial = requestedSerial.load();
        if (serial == 0) return {};
        const Ticket result {serial, requestedSlot.load(), requestedOpenGeneration.load(), requestedActivation.load()};
        return requestedSerial.load() == serial ? result : Ticket {};
    }

    std::uint64_t nextSerial = 0; // Working thread only.
    std::atomic<std::uint64_t> activation {2};
    std::atomic<std::uint64_t> requestedSerial {0}, requestedSlot {0}, requestedOpenGeneration {0}, requestedActivation {0};
    std::atomic<std::uint64_t> observedSerial {0};
};
}

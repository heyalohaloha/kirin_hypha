#pragma once
#include "ProductWaitCause.h"
#include "kirin_hypha_measure_signal_ffi.h"
#include <atomic>
#include <cstdint>
#include <memory>
namespace hypha::signal_measure
{
struct NativeTrialLifetime final
{
    std::shared_ptr<KirinSignalTrialOwner> owner;
    std::atomic<bool> publishedTogether { false }, reclaimed { false }, detached { false };
    static_assert (std::atomic<bool>::is_always_lock_free);
    // The first native reason this take was detached; read off RT.
    std::atomic<std::uint8_t> endCause { 0 };
    static_assert (std::atomic<std::uint8_t>::is_always_lock_free);
    void noteEnd (signal_product::wait_cause::Cause cause) noexcept
    {
        std::uint8_t empty = 0;
        endCause.compare_exchange_strong (empty, static_cast<std::uint8_t> (cause));
    }
    // Lock-free; also called on the audio thread.
    void detach (signal_product::wait_cause::Cause cause) noexcept
    {
        noteEnd (cause);
        detached.store (true, std::memory_order_seq_cst);
    }
};
}

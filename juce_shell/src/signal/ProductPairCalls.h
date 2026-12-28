#pragma once
// The Rust owner calls one POST pair makes. Included by ProductPair.h.
#include "ProductRenderClock.h"
#include "ProductDenseSweepApi.h"
#include "ProductAddedPointsApi.h"
#include "ProductCurrentItem.h"

namespace hypha::signal_product
{
extern "C" std::uint8_t kirin_hypha_product_dense_sweep(const KirinSignalTrialOwner*, NativeDenseSweep*, std::uint32_t version, std::uint32_t bytes) noexcept;
extern "C" std::uint8_t kirin_hypha_product_added_points (const KirinSignalTrialOwner*, NativeAddedPoints*, std::uint32_t version, std::uint32_t bytes) noexcept;
extern "C" std::uint8_t kirin_hypha_product_result (const KirinSignalTrialOwner*, NativeResult*, std::uint32_t) noexcept;
extern "C" Word kirin_hypha_product_continuation (const KirinSignalTrialOwner*) noexcept;
extern "C" bool kirin_hypha_product_stage (const KirinSignalTrialOwner*, std::uint8_t*, std::int16_t*) noexcept;
extern "C" bool kirin_hypha_product_window (
    const KirinSignalTrialOwner*, std::int64_t*, std::int64_t*) noexcept;
extern "C" KirinSignalTrialOwner* kirin_hypha_product_next (
    KirinSignalTrialOwner*, const PreparedRun*, std::uint32_t, std::uint8_t) noexcept;
extern "C" bool kirin_hypha_product_first_pilot_return_seen (
    const KirinSignalTrialOwner*, Word, Word, Word) noexcept;
extern "C" bool kirin_hypha_product_marker_changed (const KirinSignalTrialOwner*) noexcept;
extern "C" std::uint8_t kirin_hypha_product_withdrawn (const KirinSignalTrialOwner*) noexcept;
extern "C" void kirin_hypha_signal_native_pre_end (KirinSignalTrialOwner*,
    Word, Word, Word, Word, Word, Word, std::int64_t) noexcept;
}

#pragma once

#include "kirin_hypha_reference_board_ffi.h"
#include "kirin_hypha_watch_reference_ffi.h"
#include <algorithm>
#include <optional>

namespace hypha::reference_audition
{
// An immutable copy; the board handle and its reads remain on its worker.
// A wire returned below borrows only this copy for one synchronous FFI call.
struct ReferenceWatchMeterReceipt
{
    KirinRefBoardSummary summary {};
    KirinRefBoardSpectrum spectrum {};
    KirinRefBoardSpace space {};
    double observedAtMs = 0.0;
    uint64_t overflowEpoch = 0; // Local queue identity; never serialized into Watch.
    bool hasSpectrum = false, hasSpace = false;

    // The worker is also used by read-only native targets without the
    // POST projection. Comparing the receipt identity needs no projection.
    bool sameObservation (const ReferenceWatchMeterReceipt& other) const noexcept
    {
        return std::equal (summary.identity, summary.identity + 8, other.summary.identity);
    }
    std::optional<KirinWatchReferenceMetersV1> matchedCue(int64_t sourceStart, int64_t sourceEnd) const noexcept;
};
}

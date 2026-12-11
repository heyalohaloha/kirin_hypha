#pragma once

#include "kirin_hypha_reference_board_ffi.h"
#include "kirin_hypha_watch_reference_ffi.h"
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
    bool hasSpectrum = false, hasSpace = false;

    bool sameObservation (const ReferenceWatchMeterReceipt&) const noexcept;
    std::optional<KirinWatchReferenceMetersV1> matchedCue(int64_t sourceStart, int64_t sourceEnd) const noexcept;
};
}

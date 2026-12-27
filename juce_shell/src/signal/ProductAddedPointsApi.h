#pragma once
#include "ProductSignalApi.h"
#include <array>
#include <cstddef>
#include <memory>

namespace hypha::signal_product
{
// The sweep's added frequencies. A layout of its own: NativeResult and its 32
// rows stay as they are. A row is laid out like a row of NativeResult: of the
// sweep (0 flags, 1 Hz, 3 phase, 4 group delay, 7 gain, 8 raw phase), or of the
// pink that follows it (0 flags, 1 Hz, 2 coherence).
struct NativeAddedPoints
{
    std::uint32_t version {}, bytes {}, count {}, rate {};
    std::uint64_t run {}, session {}, generation {}, plan {}, receipt {};
    std::array<std::array<double, 11>, 6> rows {};
};
static_assert (offsetof (NativeAddedPoints, rows) == 56 && sizeof (NativeAddedPoints) == 584);
// The added points that travelled with this very result, once. Null if none.
#if KIRIN_HYPHA_PRE_DISPLAY // PRE has no registry and no result of its own
inline std::unique_ptr<NativeAddedPoints> takeAddedPoints (Word, const NativeResult&) noexcept { return {}; }
#else
std::unique_ptr<NativeAddedPoints> takeAddedPoints (Word serial, const NativeResult&) noexcept;
#endif
}

#pragma once
#include "ProductAutoRows.h"

namespace hypha::signal_product
{
// All or nothing: a refused item leaves no half-written row or point behind.
// A left-over point has no owner in the saved file and would block the save.
inline bool commitAuto (measure_face::AutoSnapshot& list, const NativeResult& item,
                        const HostEvidence& host, std::vector<FloorUse>& upperBounds)
{
    auto next = list;
    auto bounds = upperBounds;
    if (! appendAuto (next, item, host, bounds)) return false;
    list = std::move (next);
    upperBounds = std::move (bounds);
    return true;
}
}

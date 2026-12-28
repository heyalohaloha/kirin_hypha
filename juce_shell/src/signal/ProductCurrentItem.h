#pragma once
#include "ProductSignalApi.h"
#include <cstddef>

struct KirinSignalTrialOwner;

namespace hypha::signal_product
{
struct ProductCurrentItemV1
{
    Word pair {}, plan {}, nativeRun {}, take {}, preparation {}, clock {}, list {}, stamp {};
    double programHz {};
    std::uint32_t ordinal {};
    std::int16_t levelCdbfs {};
    std::uint8_t family {}, phase {};
};
static_assert (sizeof (ProductCurrentItemV1) == 80 && alignof (ProductCurrentItemV1) == 8
               && offsetof (ProductCurrentItemV1, programHz) == 64
               && offsetof (ProductCurrentItemV1, ordinal) == 72
               && offsetof (ProductCurrentItemV1, phase) == 79);
extern "C" bool kirin_hypha_product_current_item (const KirinSignalTrialOwner*, ProductCurrentItemV1*) noexcept;

struct CurrentPostItem
{
    PreparedRun expected; // existing POST owner, not reconstructed from result rows
    ProductCurrentItemV1 item;
};
bool readCurrentPostItem (const EndpointLease&, CurrentPostItem&) noexcept;
}

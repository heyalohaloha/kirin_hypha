#pragma once
#include "kirin_hypha_ffi.h"

namespace hypha::tests
{
constexpr bool isolatedMeasurementStayedInactive (int raw, int display, bool explicitVst3Bypass) noexcept
{
    return raw == KIRIN_SIGNAL_STATE_INACTIVE
        && display == (explicitVst3Bypass ? KIRIN_SIGNAL_STATE_BYPASSED : KIRIN_SIGNAL_STATE_INACTIVE);
}
static_assert (isolatedMeasurementStayedInactive (0, 0, false));
static_assert (isolatedMeasurementStayedInactive (0, 2, true));
static_assert (! isolatedMeasurementStayedInactive (0, 2, false));
static_assert (! isolatedMeasurementStayedInactive (0, 0, true));
static_assert (! isolatedMeasurementStayedInactive (1, 2, true));
static_assert (! isolatedMeasurementStayedInactive (2, 2, true));
static_assert (! isolatedMeasurementStayedInactive (-1, 0, false));
}

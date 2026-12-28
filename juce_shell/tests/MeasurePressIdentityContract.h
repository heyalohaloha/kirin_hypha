#pragma once
#include "../src/signal/ProductAutoRunIdentity.h"

using hypha::signal_product::isCurrentAutoPoint;
using hypha::signal_product::autoPresentationRun;
static_assert (autoPresentationRun (true, 3, 25, 25, 25, 11, 20, 1, true) == 11);
static_assert (! autoPresentationRun (true, 3, 25, 25, 25, 11, 20, 1, false));
static_assert (! autoPresentationRun (true, 3, 25, 25, 24, 11, 20, 1, true));
static_assert (! autoPresentationRun (true, 3, 25, 24, 25, 11, 20, 1, true));
static_assert (! autoPresentationRun (false, 3, 25, 25, 25, 11, 20, 1, true));
static_assert (! autoPresentationRun (true, 3, 20, 20, 20, 11, 20, 1, true));
static_assert (! autoPresentationRun (true, 2, 25, 25, 25, 11, 20, 1, true));
static_assert (! autoPresentationRun (true, 0, 42, 42, 31, 11, 31, 7, true));
static_assert (hypha::signal_product::autoRevokedPresentationRun (31, 11, 42, 31, true) == 11 && hypha::signal_product::autoRevokedPresentationRun (0, 11, 42, 31, true) == 0);
static_assert (isCurrentAutoPoint (31, 31) && !isCurrentAutoPoint (49, 31));
static_assert (!isCurrentAutoPoint (0, 0) && !isCurrentAutoPoint (31, 30));

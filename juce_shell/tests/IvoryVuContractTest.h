#pragma once

#include "../src/HyphaHybridVuPainter.h"

namespace hypha::tests::ivory_vu_contract
{
bool compareReviewedIvoryStaticArt (const hybrid_vu::State&);
void measureFramePerformance (const KirinMeterSession&, const KirinWatchDisplay&);
}

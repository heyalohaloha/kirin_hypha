#include "../PluginProcessor.h"
#include "../measure/MeasureReleaseHint.h"

// The U07Q qualification build leaves out the product SIGNAL controller
// (cmake/ProductSignal.cmake). The editor still asks these two questions, so the
// qualification build answers them here: qualification owns its own
// hold/receipt/repair lane and never reports a product transient block.
const char* KirinHyphaProcessorBase::signalProductTransientBlock() const noexcept
{
    return nullptr;
}

const char* KirinHyphaProcessorBase::signalProductReleaseHint() noexcept
{
    return hypha::measure_face::releaseHint (hypha::measure_face::ReleaseObservation::other);
}

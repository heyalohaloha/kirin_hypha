#pragma once

#include "OutputOwnership.h"
#include "HyphaComparisonNotices.h"

namespace hypha::output_owner
{
// 表が断った理由を、押した利用者に言う文（R-28。日本語は表示のときに訳す）。
inline const char* refusalText (Reason reason) noexcept
{
    switch (reason)
    {
        case Reason::layout:             return "Use mono or stereo. Retry when ready.";
        case Reason::restoring:          return "LISTEN is restoring; try again in a moment";
        case Reason::liveReturning:      return "Ended; POST back to normal within 0.5 s";
        case Reason::returnFirst:        return "Press RETURN first";
        case Reason::liveComparison:     return comparison_ui::endThenRetry;
        case Reason::blindRunning:       return "End Blind Compare first";
        case Reason::recordRunning:      return "Finish Record first";
        case Reason::referenceReturning: return "A is returning to normal level";
        case Reason::auditionRunning:    return "Press A in REF first";
        case Reason::signalMeasurement: return "End the SIGNAL measurement first";
        case Reason::offlineRender:      return "Wait for render to end";
        case Reason::none:               break;
    }
    return "";
}
}

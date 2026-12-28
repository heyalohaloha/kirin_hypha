#pragma once
#include "HyphaFaultTriggers.h"
#include "HyphaMetricNeedle.h"
#include "app_compare/PostHelperRefControl.h"
#include "measure/AutoEndCopy.h"
#include "signal/MeasureAdmissionFeedback.h"

namespace hypha::fault
{
constexpr Id appFailure (const app_compare::PostAppSnapshot& app, bool supported)
{
    using Reason = app_compare::PostHelperLifecycle::Reason;
    using Phase = app_compare::PostAppSnapshot::Phase;
    if (! supported || ! app.twoMix || app.phase == Phase::hidden) return Id::none;
    if (app_compare::showsAppReturnPending (app)) return Id::none;
    if (app.volumeNeedsHand) return Id::appVolume;
    if (app.replacementFailure == Reason::startFailure || app.replacementFailure == Reason::appListFailed)
        return Id::appStart;
    if (app.phase != Phase::unavailable && app.phase != Phase::recovering) return Id::none;
    switch (app.reason)
    {
        case Reason::deadline: return Id::appTimeout;
        case Reason::helperExited: return Id::appExit;
        case Reason::startFailure: case Reason::appListFailed: return Id::appStart;
        case Reason::captureUnavailable: case Reason::windowsOutputInvalidated: return Id::appAudio;
        case Reason::helperOutdated: return Id::appVersion;
        case Reason::volumeRecordsFull: return Id::appVolume;
        default: return Id::none;
    }
}

inline Id metricFailure (const metric_needle::Frame& frame, metric_needle::Face selected)
{
    if (frame.face != selected || frame.liveWindowPending || frame.status != metric_needle::Status::unavailable)
        return Id::none;
    if (frame.reason == "read_failed" || frame.reason == "analysis_failed" || frame.reason == "source_unavailable")
        return Id::source;
    return Id::none;
}

inline constexpr auto buildBlock = signal_product::stoppedRegistryFeedback ("PAIR_BUILD_MISMATCH");

inline Id measurement (const juce::String& block, unsigned cause)
{
    if (block == buildBlock) return Id::build;
    if (! cause) return Id::none;
    using Kind = measure_face::AutoEndKind;
    switch (measure_face::autoEndKind (static_cast<signal_product::wait_cause::Cause> (cause)))
    {
        case Kind::audioGap: case Kind::unfinished: case Kind::lateDaw: case Kind::captureLost:
        case Kind::screenStall: case Kind::timing: case Kind::expired: case Kind::lastUnread:
        case Kind::noReturn: case Kind::signal: case Kind::unknown: return Id::interrupted;
        default: return Id::none;
    }
}
}

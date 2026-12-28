#pragma once
namespace hypha::measure_face
{
// Projection only: the result associated with the current run must not be
// described by the reason a separate, future measurement cannot start.
enum class AutoHeading { ordinary, noResult, interrupted, gaps };
constexpr AutoHeading autoHeading (bool knownIncomplete, bool interruptedResults, bool terminalWithGaps) noexcept
{
    if (knownIncomplete) return AutoHeading::noResult;
    if (interruptedResults) return AutoHeading::interrupted;
    if (terminalWithGaps) return AutoHeading::gaps;
    return AutoHeading::ordinary;
}
constexpr const char* terminalAutoResultTitleKey (bool compact) noexcept
{
    return compact ? "Finished" : "Measurement finished";
}
// The existing file presentation is a save offer, not a saved file or a resume offer.
// "no resume" is said only when the list really cannot go on, not while POST is still held.
constexpr const char* autoInterruptedSaveCopy (AutoHeading heading, bool saveAvailable, bool resumable = false,
                                               bool onRelease = false) noexcept
{
    if (heading == AutoHeading::interrupted && onRelease) return "Return the output to continue from here.";
    if (resumable && saveAvailable) return "Results so far can be saved.";
    if (heading != AutoHeading::interrupted) return nullptr;
    return saveAvailable ? "Save points; no resume." : "Save not available.";
}
constexpr bool preferCurrentAutoSummary (AutoHeading heading) noexcept
{
    return heading != AutoHeading::ordinary;
}
}

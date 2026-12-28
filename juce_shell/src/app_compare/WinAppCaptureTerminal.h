#pragma once
namespace hypha::app_compare
{
enum class WinCaptureEnd { stopped, unavailable, denied, sourceExited, timeout, outputInvalidated, recordsFull, volumesDiffer };
// Only a worker result. A manual cancellation is not capture failure,
// and none of these observations is proof of ordinary DAW return.
constexpr WinCaptureEnd winStoppedSubmission (bool cancelled, bool sourceAlive, bool expired = false) noexcept
{
    return cancelled ? WinCaptureEnd::stopped
         : ! sourceAlive ? WinCaptureEnd::sourceExited
         : expired ? WinCaptureEnd::timeout : WinCaptureEnd::unavailable;
}
}

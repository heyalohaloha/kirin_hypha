#pragma once
#if defined (_WIN32)
#include "PostAppIcon.h"
#include "PostHelperRefControl.h"
#include <atomic>
#include <cstdint>
#include <vector>

namespace hypha::app_compare
{
class RefOutput;
struct WinAppSource
{
    std::uint32_t pid {};
    std::uint64_t birth100ns {};
    juce::String name;
};

std::vector<WinAppSource> winActiveAppSources();
bool winCurrentSource (const WinAppSource&) noexcept;
juce::String winAppPath (std::int64_t pid);

enum class WinCaptureEnd { stopped, unavailable, denied, sourceExited, timeout };
struct WinCaptureSink
{
    virtual ~WinCaptureSink() = default;
    // Called on the sole background producer, never on a host audio callback.
    virtual bool service (bool primed) noexcept = 0;
    virtual void directVolume (PostAppSnapshot::DirectVolume) noexcept = 0;
};

WinCaptureEnd runWinAppCapture (const WinAppSource&, std::uint32_t rate, std::uint64_t epoch,
                               RefOutput&, const std::atomic<bool>& cancel, WinCaptureSink&);
}
#endif

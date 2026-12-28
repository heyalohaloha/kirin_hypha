#pragma once
#include <cstdint>
namespace hypha::app_compare
{
// A presentation-only wait. It never classifies the DAW driver or enables audio.
class AppSilentInputHint
{
public:
    void reset() noexcept { *this = {}; }
    bool observe (std::uint64_t epoch, std::int64_t pid, bool eligible, double nowMs, double waitMs = 3000.0) noexcept
    {
        if (! eligible || epoch == 0 || pid <= 1)
        {
            observedEpoch = 0;
            return false;
        }
        if (observedEpoch != epoch || observedPid != pid || nowMs < began)
        {
            observedEpoch = epoch;
            observedPid = pid;
            began = nowMs;
            return false;
        }
        return nowMs - began >= waitMs;
    }
private:
    std::uint64_t observedEpoch = 0;
    std::int64_t observedPid = 0;
    double began = 0.0;
};

// A receipt is historical and generation-bound: it is not playback, mute, pause,
// user permission, a current audio level or proof of returned DAW output.
constexpr const char* noCurrentAppLevel (bool live, bool returning, std::uint64_t epoch,
                                          bool acceptedFrame, bool signal) noexcept
{
    return live && !returning && epoch && acceptedFrame && !signal
         ? "Input received; no signal now" : nullptr;
}
}

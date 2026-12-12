#pragma once
#include "Clock.h"
#include "../HyphaSignalNativeCallback.h"

namespace hypha::u07q
{
// Called synchronously on the same serial callback as readHostProcessClock.
// A valid transport report is required separately from an auxiliary timestamp.
class Authority final : public signal_measure::NativeRenderAuthority
{
public:
    Authority (bool side, Word id, Word generation, Format observed,
               PairedClock& shared, const std::atomic<bool>& record,
               const std::atomic<bool>& transport)
        : isPost (side), clockId (id), epoch (generation), expected (observed),
          pair (shared), recording (record), reported (transport) {}

    bool observe (bool post, const HostProcessClock& clock, Facts& out) const noexcept override
    {
        if (post != isPost || ! reported.load (std::memory_order_acquire)
            || ! pair.observe (post, clock, expected)) return false;
        out.clockId = clockId;
        out.epoch = epoch;
        out.position = clock.auxiliary.samples;
        out.source = KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;
        out.recording = recording.load (std::memory_order_acquire) ? 2 : 1;
        return true;
    }
private:
    bool isPost;
    Word clockId, epoch;
    Format expected;
    PairedClock& pair;
    const std::atomic<bool>& recording;
    const std::atomic<bool>& reported;
};
}

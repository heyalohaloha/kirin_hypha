#pragma once
#include "Calls.h"
#include "../HyphaSignalNativeCallback.h"

namespace hypha::u07q
{
// Called synchronously on the same serial callback as readHostProcessClock.
// A valid transport report is required separately from an auxiliary timestamp.
class Authority final : public signal_measure::NativeRenderAuthority
{
public:
    Authority (bool side, Word id, Word generation, Format observed,
               std::shared_ptr<Run> shared, const std::atomic<bool>& record,
               const std::atomic<bool>& transport)
        : isPost (side), clockId (id), epoch (generation), expected (observed),
          pin (std::move (shared)), run (*pin), recording (record), reported (transport) {}

    bool observe (bool post, const HostProcessClock& clock, Facts& out) const noexcept override
    {
        // After quiet release POST no longer calls observe. A further PRE
        // callback before control reclamation must not open a new interval.
        if (run.releasedAt.load() || run.interruptedTail.pairLost.load()) return false;
        if (post != isPost || ! reported.load (std::memory_order_acquire))
        { run.abort(); return false; }
        // A revoked run may only furnish fresh facts for POST quiet release.
        if (run.relative.ticket)
        {
            const bool valid = run.relative.ticket == run.binding.run && run.relative.qualified.load()
                && clockId == run.binding.plan && epoch == run.binding.preparation && (post || ! run.failed.load());
            const bool stamped = valid && (run.needsInterruptedTail()
                ? post && run.interruptedTail.take (clock.callbackNanos, out.position)
                : run.relative.stamps[post ? 1 : 0].take (clock.callbackNanos, out.position));
            if (! stamped)
            { run.abort(); return false; }
            out.source = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
        }
        else
        {
            if (! nativeClock (clock, expected)
                || (run.failed.load() ? ! post : ! run.clock.observe (post, clock, expected)))
            { run.abort(); return false; }
            out.position = clock.auxiliary.samples;
            out.source = KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;
        }
        out.clockId = clockId;
        out.epoch = epoch;
        out.recording = recording.load (std::memory_order_acquire) ? 2 : 1;
        return true;
    }
private:
    bool isPost;
    Word clockId, epoch;
    Format expected;
    std::shared_ptr<Run> pin;
    Run& run;
    const std::atomic<bool>& recording;
    const std::atomic<bool>& reported;
};
}

#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <cmath>

namespace hypha::tests
{
// Host-driven native fixtures still need a periodic callback while a worker
// publishes asynchronously. Pace only the fixture, and notify its existing
// owner thread to run each callback; the timer never touches the processor.
class FixtureTickNotification final : private juce::HighResolutionTimer
{
public:
    explicit FixtureTickNotification (int milliseconds) { startTimer (milliseconds); }
    ~FixtureTickNotification() override { stopTimer(); }

    bool before (double deadline)
    {
        const auto remaining = deadline - juce::Time::getMillisecondCounterHiRes();
        if (remaining <= 0.0) return false;
        pulse.reset();
        return pulse.wait (static_cast<int> (std::ceil (remaining)))
            && juce::Time::getMillisecondCounterHiRes() < deadline;
    }

private:
    void hiResTimerCallback() override { pulse.signal(); }
    juce::WaitableEvent pulse;
};
}

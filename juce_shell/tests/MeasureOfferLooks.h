#pragma once
// The start is offered after one second of looks less than 250 ms apart (observeOffer). A look this
// machine took later than that starts the second again, so only looks in time are counted.
// False when this machine never looked for one second in time: nothing about the button is known.
#include <juce_core/juce_core.h>
#include <cstdint>

namespace hypha::tests
{
template <typename View>
bool lookUntilOffered (View& view, std::uint64_t generation, bool ready = true, const juce::String& blocker = {})
{
    const auto clock = [] { return juce::Time::getMillisecondCounterHiRes(); };
    auto lastLook = clock();
    int inTime = 0;
    for (int look = 0; inTime < 13 && look < 200; ++look)
    {
        juce::Thread::sleep (100);
        const auto before = clock();
        view.setSignalControls (generation, ready, blocker);
        inTime = clock() - lastLook < 250.0 ? inTime + 1 : 0;
        lastLook = before;
    }
    return inTime >= 13;
}
}

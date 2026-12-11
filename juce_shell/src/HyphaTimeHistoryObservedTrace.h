#pragma once

#include <juce_graphics/juce_graphics.h>

namespace hypha::time_history
{
    // A single valid observation is neither a missing point nor a line across a gap.
    struct ObservedTrace
    {
        void add (float x, float y, bool newRun)
        {
            if (newRun)
            {
                finish();
                line.startNewSubPath (x, y);
            }
            else
                line.lineTo (x, y);
            single = newRun;
            last = { x, y };
        }

        // Leave the last isolated point to the caller when it has a dedicated latest marker.
        void finish()
        {
            if (single)
                isolated.addEllipse (last.x - 0.9f, last.y - 0.9f, 1.8f, 1.8f);
            single = false;
        }

        juce::Path line, isolated;

    private:
        juce::Point<float> last {};
        bool single = false;
    };
}

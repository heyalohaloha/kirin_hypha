#pragma once

#include "HyphaMonotoneCurve.h"

namespace hypha::time_history
{
    // A single valid observation is neither a missing point nor a line across a gap.
    struct ObservedTrace
    {
        void add (float x, float y, bool newRun)
        {
            if (newRun) finish();
            run.push_back ({ x, y });
        }

        // line に引くのはここ。描く前に必ず呼ぶ。
        void finish()
        {
            if (run.size() == 1u)
                isolated.addEllipse (run.front().x - 0.9f, run.front().y - 0.9f, 1.8f, 1.8f);
            else if (! run.empty())
            {
                line.startNewSubPath (run.front());
                monotone_curve::appendThrough (line, run);
            }
            run.clear();
        }

        juce::Path line, isolated;

    private:
        std::vector<juce::Point<float>> run;
    };
}

#pragma once

#include "AppCompareMonitor.h"

namespace hypha::app_compare
{
// The App's last 5 ms, held so that A comes back through a linear crossfade instead of a cut.
// Audio thread (or a quiescent owner) only. Fixed storage.
class AppSwitchFade final
{
public:
    // "weight": the App share of the last written sample. "unsent": frames of the monitor's last
    // block that were computed but never written.
    template<int maxFrames>
    void start (AppMonitor<maxFrames>& monitor, int appChannels, double weight, int unsent = 0) noexcept
    {
        channels = appChannels;
        start_ = weight;
        length = monitor.drain (pcm.data(), appChannels, unsent);
        position = 0;
        if (weight <= 0) length = 0;
    }
    void clear() noexcept { length = position = 0; }
    // Silence was playing, perhaps still under the end of a fade into it: A comes up from exactly that.
    void fromSilence (int frames, int appChannels) noexcept
    {
        frames = std::clamp (frames, 0, static_cast<int> (pcm.size() / 2));
        for (int i = 0; i < frames; ++i)
        {
            const int from = position + i;
            // That end keeps its own slope: apply() takes the new, never larger share off again.
            const double w = from < length ? start_ * (1.0 - static_cast<double> (from) / length)
                                                 / (1.0 - static_cast<double> (i) / frames) : 0.0;
            for (size_t ch = 0; ch < 2; ++ch)
                pcm[static_cast<size_t> (2 * i) + ch] = w > 0 ? static_cast<float> (pcm[static_cast<size_t> (2 * from) + ch] * w) : 0.f;
        }
        channels = appChannels;
        start_ = 1;
        length = frames;
        position = 0;
    }
    // A was playing (a bypass or another audition has just ended) and silence follows: A goes down into it.
    // Called while out still holds A.
    void fromDaw (const float* const* out, int frames, int longest, int outChannels) noexcept
    {
        length = std::clamp (std::min (frames, longest), 0, static_cast<int> (pcm.size() / 2));
        channels = outChannels;
        for (int i = 0; i < length; ++i)
            for (int ch = 0; ch < channels; ++ch) pcm[static_cast<size_t> (2 * i + ch)] = out[ch][i];
        start_ = 1;
        position = 0;
    }
    bool pending() const noexcept { return position < length; }
    int channelCount() const noexcept { return channels; }

    // out holds A. The App share runs from where it was down to nothing.
    void apply (float* const* out, int frames) noexcept
    {
        for (int i = 0; i < frames && position < length; ++i, ++position)
        {
            const double w = start_ * (1.0 - static_cast<double> (position) / length);
            for (int ch = 0; ch < channels; ++ch)
            {
                const double a = out[ch][i], app = pcm[static_cast<size_t> (2 * position + ch)];
                out[ch][i] = static_cast<float> (a + (app - a) * w);
            }
        }
    }

private:
    std::array<float, AppLookaheadLimiter::maxDelay * 2> pcm {};
    double start_ = 0;
    int length = 0, position = 0, channels = 1;
};
}

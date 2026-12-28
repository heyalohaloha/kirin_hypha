#pragma once

#include "HyphaHostBlockGeometry.h"
#include "kirin_hypha_playback_ingress.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <new>
#include <utility>

namespace hypha
{
// For one POST processor, once something reads the runs it separates. No product processor owns
// one: until 12-25 every POST metered its whole input a second time here and nobody took the
// result (250 wakes a second, 1.8 % of a core and 6 MB for each instance).
// The host's prepare/release/destruction must quiesce callbacks. Message-thread deferred engine
// rebuilds do not touch it.
class PlaybackIngressOwner
{
public:
    enum class Transport : uint32_t { unknown = 0, stopped = 1, playing = 2 };

    PlaybackIngressOwner() = default;
    PlaybackIngressOwner (const PlaybackIngressOwner&) = delete;
    PlaybackIngressOwner& operator= (const PlaybackIngressOwner&) = delete;
    ~PlaybackIngressOwner() { release(); }

    void prepare (double rateHz, int channelCount, int maximumBlock) noexcept
    {
        release();
        if (! std::isfinite (rateHz) || rateHz < 8000 || rateHz > 384000
            || std::floor (rateHz) != rateHz || channelCount < 1 || channelCount > 2)
            return;
        const auto frames = preparedHostBlockFrames (maximumBlock);
        // Keep one explicit ceiling for the capture ring; the normal meter
        // keeps its existing behaviour for a host declaring a larger size.
        if (frames > kOversizeHeadroomFrames)
            return;
        auto storage = std::unique_ptr<float[]> (new (std::nothrow) float[static_cast<size_t> (frames) * channelCount]);
        if (! storage)
            return;
        if (source == 0)
            source = nextSource.fetch_add (1, std::memory_order_relaxed);
        if (epoch == UINT64_MAX || ! kirin_playback_ingress_prepare_slot (
                &owner, source, ++epoch, static_cast<uint32_t> (channelCount),
                static_cast<uint32_t> (std::max (1, maximumBlock))))
            return;
        channels = channelCount;
        rate = static_cast<uint32_t> (rateHz);
        capacity = frames;
        scratch = std::move (storage);
    }

    void release() noexcept
    {
        if (owner != nullptr)
            (void) kirin_playback_ingress_release_slot (&owner, &lastRelease);
        scratch.reset();
        channels = capacity = 0;
        rate = 0;
    }

    void observe (const float* const* input, int inputChannels, int frames,
                  Transport transport, bool projectPosition, int64_t start,
                  bool offline, bool excluded) noexcept
    {
        if (owner == nullptr)
            return;
        const KirinPlaybackObservation clock { start, static_cast<uint32_t> (std::max (0, frames)),
            rate, static_cast<uint32_t> (transport), projectPosition ? 1u : 0u, offline ? 1u : 0u };
        // Preserve actual stops/unknown transport without treating missing
        // PCM or an offline render as silence. No clipping a block in half.
        if (transport != Transport::playing || offline || frames == 0)
        {
            (void) kirin_playback_ingress_observe (owner, clock, 0, nullptr, 0);
            return;
        }
        if (excluded || ! projectPosition || frames < 0 || frames > capacity
            || inputChannels != channels || input == nullptr
            || input[0] == nullptr || (channels == 2 && input[1] == nullptr))
        {
            (void) kirin_playback_ingress_observe (owner, clock, 1, nullptr, 0);
            return;
        }
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
                scratch[static_cast<size_t> (i) * channels + ch] = input[ch][i];
        (void) kirin_playback_ingress_observe (owner, clock, 2, scratch.get(),
                                             static_cast<size_t> (frames) * channels);
    }

private:
    static inline std::atomic<uint64_t> nextSource { 1 }; // used by non-RT prepare only
    KirinPlaybackIngress* owner = nullptr;
    KirinPlaybackIngressSummary lastRelease {};
    std::unique_ptr<float[]> scratch;
    uint64_t source = 0, epoch = 0;
    uint32_t rate = 0;
    int channels = 0, capacity = 0;
};
}

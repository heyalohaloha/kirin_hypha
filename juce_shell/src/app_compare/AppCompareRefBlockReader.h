#pragma once
#include "../HyphaAppCompareReceiver.h"
#include <algorithm>
#include <memory>

namespace hypha::app_compare
{
// Audio-thread-only reblocking of a single already-validated stream. Bounded
// storage, no resampling; never authorize a partially filled host block.
class RefBlockReader final
{
public:
    // Dedicated trial queue: a full 8192-frame callback can receive 64
    // 128-frame packets between callbacks. The general receiver stays at four.
    static constexpr unsigned packetSlots = 64;
    using Capture = kirin::app_compare::Receiver<packetSlots>;
    // The host can ask for more than one wire packet. Keep the wire limit
    // and the oldest-packet deadline unchanged.
    static constexpr int maxFrames = 8192;

    void reset() noexcept { offset = 0; packet.frames = 0; read = queued = 0; lease = 0; }
    explicit RefBlockReader (bool retainPartial = false) : retainPartialFrames (retainPartial) {}
    void drain (Capture& receiver, std::uint64_t now) noexcept
    {
        receiver.consumeRetirement();
        reset(); // A was selected: never play a leftover tail after the next switch.
        for (unsigned n = 0; n < packetSlots && receiver.acquire (packet, now); ++n) {}
        reset();
    }

    bool assemble (Capture& receiver, int frames, int channels, std::uint64_t now) noexcept
    {
        if (receiver.consumeRetirement()) reset();
        if (frames < 1 || frames > maxFrames || channels < 1 || channels > 2)
        { reset(); return false; }
        if ((queued != 0 && (layout != channels
             || ! receiver.authorizeTransientOutput (lease, storage->timestamps[read], now)))
            || (offset < packet.frames && (packet.channels != static_cast<unsigned> (channels)
             || ! receiver.authorizeTransientOutput (packet, now))))
        { reset(); return false; }
        layout = channels;
        // Every acquired packet has at least one frame, so the frame deficit is
        // an upper bound on the number of packet acquisitions in this callback.
        auto pullsRemaining = frames - queued;
        while (queued < frames)
        {
            if (offset >= packet.frames)
            {
                offset = 0;
                if (pullsRemaining-- == 0 || ! receiver.acquire (packet, now))
                {
                    if (! retainPartialFrames || (queued != 0
                        && ! receiver.authorizeTransientOutput (lease, storage->timestamps[read], now))) reset();
                    return false;
                }
            }
            if (packet.channels != static_cast<unsigned> (channels)
                || ! receiver.authorizeTransientOutput (packet, now)
                || (queued != 0 && packet.lease != lease))
            { reset(); return false; }
            lease = packet.lease;
            const auto take = std::min (frames - queued, static_cast<int> (packet.frames - offset));
            for (int i = 0; i < take; ++i)
            {
                const auto slot = (read + queued + i) % maxFrames;
                storage->timestamps[slot] = packet.captureNs;
                for (int ch = 0; ch < channels; ++ch)
                    storage->ring[slot * 2 + ch] = packet.samples[(offset + i) * channels + ch];
            }
            queued += take;
            offset += static_cast<unsigned> (take);
        }
        start = read;
        oldestCapture = storage->timestamps[start];
        for (int i = 1; i < frames; ++i)
            oldestCapture = std::min (oldestCapture, storage->timestamps[(start + i) % maxFrames]);
        if (! current (receiver, now)) { reset(); return false; }
        read = (read + frames) % maxFrames;
        queued -= frames;
        return true;
    }

    bool current (Capture& receiver, std::uint64_t now) const noexcept
    { return receiver.authorizeTransientOutput (lease, oldestCapture, now); }

    std::uint32_t outputLease() const noexcept { return lease; }
    std::uint64_t oldest() const noexcept { return oldestCapture; }
    float sample (int i) const noexcept { return storage->ring[((start + i / layout) % maxFrames) * 2 + i % layout]; }
private:
    Capture::OutputBlock packet;
    struct HostStorage
    {
        std::array<float, maxFrames * 2> ring {};
        std::array<std::uint64_t, maxFrames> timestamps {};
    };
    std::unique_ptr<HostStorage> storage = std::make_unique<HostStorage>();
    const bool retainPartialFrames;
    int read = 0, queued = 0, start = 0, layout = 1;
    std::uint32_t offset = 0, lease = 0;
    std::uint64_t oldestCapture = 0;
};
}

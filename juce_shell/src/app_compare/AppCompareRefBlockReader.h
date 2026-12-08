#pragma once
#include "../HyphaAppCompareReceiver.h"
#include <algorithm>

namespace hypha::app_compare
{
// Audio-thread-only reblocking of a single already-validated stream. Bounded
// storage, no resampling; never authorize a partially filled host block.
class RefBlockReader final
{
public:
    using Capture = kirin::app_compare::Receiver<>;
    static constexpr int maxFrames = static_cast<int> (kirin::app_compare::wire::maxFrames);

    void reset() noexcept { offset = 0; packet.frames = 0; }
    void drain (Capture& receiver, std::uint64_t now) noexcept
    {
        reset(); // A was selected: never play a leftover tail after the next switch.
        for (unsigned n = 0; n < 4 && receiver.acquire (packet, now); ++n) {}
        reset();
    }

    bool assemble (Capture& receiver, int frames, int channels, std::uint64_t now) noexcept
    {
        if (frames < 1 || frames > maxFrames || channels < 1 || channels > 2)
        { reset(); return false; }
        unsigned pulls = 0;
        int written = 0;
        while (written < frames)
        {
            if (offset >= packet.frames)
            {
                offset = 0;
                if (++pulls > 4 || ! receiver.acquire (packet, now))
                { reset(); return false; }
            }

            if (packet.channels != static_cast<std::uint32_t> (channels)
                || ! receiver.authorizeTransientOutput (packet, now))
            { reset(); return false; }
            if (written == 0)
            {
                oldestCapture = packet.captureNs;
                lease = packet.lease;
            }
            if (packet.lease != lease) { reset(); return false; }
            const auto copyFrames = std::min (frames - written, static_cast<int> (packet.frames - offset));
            for (int i = 0; i < copyFrames * channels; ++i)
                block[written * channels + i] = packet.samples[offset * channels + i];
            written += copyFrames;
            offset += static_cast<std::uint32_t> (copyFrames);
        }
        return current (receiver, now);
    }

    bool current (Capture& receiver, std::uint64_t now) const noexcept
    { return receiver.authorizeTransientOutput (lease, oldestCapture, now); }

    float sample (int i) const noexcept { return block[static_cast<std::size_t> (i)]; }
private:
    Capture::OutputBlock packet;
    std::array<float, maxFrames * 2> block {};
    std::uint32_t offset = 0, lease = 0;
    std::uint64_t oldestCapture = 0;
};
}

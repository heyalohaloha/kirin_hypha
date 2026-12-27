#pragma once

#include <cstddef>
#include <cstdint>

namespace hypha
{
// The descriptor names an exact subrange of the original A buffer. Check every
// dimension before touching prepare-time scratch; a rejected window is never PCM.
template <class Buffer>
bool validHostMeasurementWindow (const Buffer& buffer, int start, int end,
                                 std::uint64_t frames, std::size_t capacity) noexcept
{
    const auto channels = buffer.getNumChannels();
    return channels > 0 && start >= 0 && end >= start && end <= buffer.getNumSamples()
        && static_cast<std::uint64_t> (end - start) == frames
        && frames <= capacity / static_cast<std::size_t> (channels);
}

template <class Buffer>
bool copyHostMeasurementWindow (const Buffer& buffer, int start, int end,
                                std::uint64_t frames, float* scratch, std::size_t capacity) noexcept
{
    if (! validHostMeasurementWindow (buffer, start, end, frames, capacity)
        || (frames != 0 && scratch == nullptr))
        return false;
    // One pass per channel: the channel pointer is read once, not once per sample.
    const auto channels = buffer.getNumChannels();
    const auto count = static_cast<std::size_t> (frames);
    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* source = buffer.getReadPointer (channel) + start;
        auto* destination = scratch + channel;
        for (std::size_t frame = 0; frame < count; ++frame)
            destination[frame * static_cast<std::size_t> (channels)] = static_cast<float> (source[frame]);
    }
    return true;
}
}

#pragma once

#include "../HyphaAppCompareWire.h"
#include <array>
#include <chrono>

namespace hypha::app_compare
{
// Worker-owned incremental read buffer. Prefix and body are both bounded.
// The producer may split writes, but bytes do not survive loss of ownership.
class PostHelperAudioFraming final
{
public:
    using Time = std::chrono::steady_clock::time_point;
    static constexpr auto frameTimeout = std::chrono::milliseconds(700);
    bool expired(Time first, Time now) const noexcept { return pending() && now >= first + frameTimeout; }
    enum class Read { partial, complete, invalid, alive }; // alive: a zero length, no frame
    static constexpr auto minimumPayload = kirin::app_compare::wire::headerBytes
        + kirin::app_compare::wire::audioHeaderBytes + 4;
    static constexpr auto maximumPayload = kirin::app_compare::wire::headerBytes
        + kirin::app_compare::wire::extensionLimit + kirin::app_compare::wire::maxBodyBytes;

    std::uint8_t* writeAt() noexcept
    {
        return prefixRead < length.size() ? length.data() + prefixRead : buffer.data() + filled;
    }
    std::size_t remaining() const noexcept
    {
        return bad ? 0 : prefixRead < length.size() ? length.size() - prefixRead : target - filled;
    }
    Read commit(std::size_t count) noexcept
    {
        if (count == 0 || count > remaining())
        {
            bad = true;
            return Read::invalid;
        }
        if (prefixRead < length.size())
        {
            prefixRead += count;
            if (prefixRead == length.size())
            {
                target = kirin::app_compare::wire::load32(length.data());
                if (target == 0)
                {
                    prefixRead = 0;
                    return Read::alive;
                }
                if (target < minimumPayload || target > maximumPayload)
                {
                    bad = true;
                    return Read::invalid;
                }
            }
            return Read::partial;
        }
        filled += count;
        return filled == target ? Read::complete : Read::partial;
    }
    bool pending() const noexcept { return prefixRead != 0; }
    const std::uint8_t* packet() const noexcept { return buffer.data(); }
    std::size_t size() const noexcept { return filled; }
    void clear() noexcept
    {
        volatile std::uint8_t* bytes = buffer.data();
        for (std::size_t i = 0; i < filled; ++i)
            bytes[i] = 0;
        length = {};
        prefixRead = filled = target = 0;
        bad = false;
    }
    ~PostHelperAudioFraming() { clear(); }

private:
    std::array<std::uint8_t, 4> length {};
    std::array<std::uint8_t, maximumPayload> buffer {};
    std::size_t prefixRead = 0, filled = 0, target = 0;
    bool bad = false;
};
}

#pragma once
#include <cstdint>
#include <string_view>

// A stopped DAW delivers its device buffer, or an even part of it. A choice that
// cannot produce the delivered blocks is asked about once; the same choice again
// for the same preparation is the user's answer. Nothing is selected for them.
// Two hosts were also recorded delivering one larger size while stopped, whatever
// the device buffer: a choice that divides it is taken at the first press.
namespace hypha::signal_product::confirmed_buffer
{
constexpr bool plausible (std::uint32_t chosen, std::uint32_t delivered) noexcept
{ return delivered == 0 || chosen % delivered == 0; }

// Only what a saved stopped measurement showed (block_frames over buffer_frames):
// Windows Pro Tools AAX 256 -> 1024, Mac Studio Pro VST3 and AU 256 -> 2048. Anything else is asked.
constexpr bool deliversLarger (std::uint8_t wrapper, std::string_view name, bool windows,
                               std::uint32_t delivered) noexcept
{
    return (windows && wrapper == 3 && name == "ProTools" && delivered == 1024)
        || (! windows && (wrapper == 1 || wrapper == 2) && name == "Studio Pro" && delivered == 2048);
}

struct Doubt
{
    std::uint32_t frames {}, delivered {}; // non-zero only while a question is open
    std::uint64_t prepare {};
    bool asks (std::uint32_t chosen, std::uint32_t arriving, std::uint64_t preparation,
               bool larger = false) noexcept // larger: deliversLarger
    {
        const bool answered = delivered != 0 && frames == chosen && prepare == preparation;
        *this = {};
        if (answered || plausible (chosen, arriving) || (larger && chosen && arriving % chosen == 0)) return false;
        frames = chosen; delivered = arriving; prepare = preparation;
        return true;
    }
};
}

#pragma once

#include <array>
#include <cstddef>

namespace hypha::reference_ui
{
// Only the presentation copy is folded to one line. Keep all other UTF-8 bytes,
// including ordinary RTL text and emoji, for the existing typography pipeline.
// The selected app, original metadata, and action routing are never changed.
template<std::size_t size>
std::array<char, size> oneLineAppDisplayName (const std::array<char, size>& source) noexcept
{
    std::array<char, size> result {};
    std::size_t used {};
    bool gap {};
    const auto byte = [&source] (std::size_t at) { return static_cast<unsigned char> (source[at]); };
    for (std::size_t at = 0; at < size && source[at] != 0;)
    {
        const auto c = byte (at);
        std::size_t separator = c >= 0x09 && c <= 0x0d ? 1 : 0;
        if (size - at >= 2 && c == 0xc2 && byte (at + 1) == 0x85) separator = 2;
        if (size - at >= 3 && c == 0xe2 && byte (at + 1) == 0x80
            && (byte (at + 2) == 0xa8 || byte (at + 2) == 0xa9)) separator = 3;
        if (separator || (gap && c == ' '))
        {
            gap = true;
            at += separator ? separator : 1;
            continue;
        }
        if (gap && used > 0 && result[used - 1] != ' ') result[used++] = ' ';
        gap = false;
        result[used++] = source[at++];
    }
    return result;
}
} // namespace hypha::reference_ui

#pragma once

#include <string>
#include <string_view>

namespace hypha::feedback_link
{
constexpr int menuAction = 50961;
struct Facts { std::string_view version, os, daw, format; };

inline std::string url (bool japanese, Facts facts)
{
    std::string result = japanese ? "https://kirinmastering.com/ja/feedback#p=hypha"
                                  : "https://kirinmastering.com/feedback#p=hypha";
    const auto ascii = [] (char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };
    const auto append = [&] (std::string_view key, std::string_view value)
    {
        if (value.empty() || value.size() > 80 || value.find_first_not_of (' ') == value.npos)
            return;
        for (const char c : value)
            if (! ascii (c) && std::string_view (" .-_()/+").find (c) == value.npos)
                return;
        result += '&';
        result += key;
        result += '=';
        constexpr char hex[] = "0123456789ABCDEF";
        for (const auto c : value)
        {
            if (ascii (c) || c == '.' || c == '-' || c == '_')
                result += c;
            else
            {
                result += '%';
                result += hex[static_cast<unsigned char> (c) >> 4];
                result += hex[static_cast<unsigned char> (c) & 15];
            }
        }
    };
    append ("v", facts.version);
    append ("os", facts.os);
    append ("daw", facts.daw);
    if (facts.format == "AU" || facts.format == "VST3" || facts.format == "AAX" || facts.format == "CLAP")
        append ("fmt", facts.format);
    return result;
}

// English menu wording is not approved yet. Both the item and a stale click
// must use the same eligibility rule. Nothing here performs network I/O.
constexpr bool available (bool japanese, bool blind) noexcept { return japanese && ! blind; }
}

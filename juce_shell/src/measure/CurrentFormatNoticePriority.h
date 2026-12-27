#pragma once
#include <string_view>
namespace hypha::measure_face
{
constexpr bool preferObservedPlaybackNotice (std::string_view control) noexcept
{
    return control == "BLOCKED PLAYING" || control == "BLOCKED AU LOGIC PLAYING";
}

constexpr bool preferCurrentFormatNotice (std::string_view control) noexcept
{
    return control == "BLOCKED NATIVE FORMAT CHANGED"
        || control == "BLOCKED VST CALLBACK SIZE CHANGING"
        || control == "BLOCKED AU FORMAT";
}
}

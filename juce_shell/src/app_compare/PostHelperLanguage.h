#pragma once

#include <cstring>

namespace hypha::app_compare
{
// The one environment entry POST gives the helper: the language of the Hypha screen.
// Not part of the private protocol: an older helper never reads it and keeps the system language.
inline constexpr const char* postHelperLanguageVariable = "HYPHA_APP_LANGUAGE";

constexpr const char* postHelperLanguageEntry (bool japanese) noexcept
{
    return japanese ? "HYPHA_APP_LANGUAGE=ja" : "HYPHA_APP_LANGUAGE=en";
}

enum class PostHelperScreenLanguage { system, english, japanese };

inline PostHelperScreenLanguage postHelperScreenLanguage (const char* value) noexcept
{
    if (value != nullptr && std::strcmp (value, "en") == 0) return PostHelperScreenLanguage::english;
    if (value != nullptr && std::strcmp (value, "ja") == 0) return PostHelperScreenLanguage::japanese;
    return PostHelperScreenLanguage::system; // started by an older POST
}
}

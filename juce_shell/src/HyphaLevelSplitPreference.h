#pragma once

#include "HyphaLevelSplit.h"
#include "HyphaUiPreferences.h"

// 新しく挿した Hypha の初めの形は、この利用者が最後に選んだ形。project を開いた時は project の値が勝つ。
namespace hypha::level_split
{
inline constexpr auto preferenceKey = "level_graph_share";

inline int parsed (const juce::String& text) noexcept
{
    return text.isNotEmpty() && text.length() <= 4 && text.containsOnly ("0123456789")
        ? storedOrDefault (text.getIntValue()) : defaultPosition;
}
inline int rememberedPosition() { return parsed (ui_preferences::read (ui_preferences::defaultFile(), preferenceKey)); }
inline void rememberPosition (int position)
{
    ui_preferences::write (ui_preferences::defaultFile(), preferenceKey, juce::String (clamped (position)));
}
}

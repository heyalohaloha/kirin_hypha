#pragma once

#include "HyphaLanguage.h"
#include "HyphaLevelSplit.h"
#include <iterator>
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::level_split
{
// MENU の「LEVELのレイアウト」。4 つの名は Kirin OS の同じ形と同じ言い方（仕事の道具としての言い方、2026-12-25）。
inline constexpr int firstAction = 4600, lastAction = 4603;
inline constexpr const char* names[] { "Larger numbers", "Standard", "Larger graph", "Largest graph" };
static_assert (std::size (names) == lastAction - firstAction + 1 && std::size (names) == std::size (presets));

inline void addMenu (juce::PopupMenu& parent, int position)
{
    juce::PopupMenu layouts;
    for (int i = 0; i < 4; ++i)
        layouts.addItem (firstAction + i, i18n::tr (names[i]), true, position == presets[std::size_t (i)]);
    parent.addSubMenu (i18n::tr ("LEVEL layout"), layouts);
}

inline std::optional<int> menuChoice (int result) noexcept
{
    if (result < firstAction || result > lastAction) return std::nullopt;
    return presets[std::size_t (result - firstAction)];
}
}

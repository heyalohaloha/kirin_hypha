#pragma once

#include "HyphaTextStyle.h"

namespace hypha::text_style
{
// 利用者の付けた曲の名が入り切らない時は、入る幅があれば真ん中を省く。長い名は後ろ（版・番号）で区別する
// ことが多い。ただし頭は半角 16 字分を必ず残し、狭い所では後ろを省くだけにする（全部の名は tooltip が出す）。
// 測る字と描く字は同じ（`shown` は画面の言語にした後の字）。
inline juce::String middleEllipsized (const juce::String& shown, const juce::Font& font, float width)
{
    const auto fits = [&font, width] (const juce::String& text)
    { return shownWidth (font, text, LabelPolicy::fixed) <= width; };
    if (width <= 0.0f || fits (shown)) return shown;
    const auto units = [] (const juce::String& text)
    {
        int count = 0;
        for (auto c = text.getCharPointer(); ! c.isEmpty();) count += c.getAndAdvance() < 0x1100 ? 1 : 2;
        return count;
    };
    const auto mark = juce::String::charToString (0x2026);
    for (int kept = shown.length() - 1; kept > 1; --kept)
    {
        int tail = kept / 3;
        while (tail > 0 && units (shown.substring (0, kept - tail)) < 16) --tail;
        const auto candidate = shown.substring (0, kept - tail).trimEnd() + mark
            + shown.substring (shown.length() - tail).trimStart();
        if (fits (candidate)) return candidate;
    }
    return mark;
}

// 選ぶ欄の「名   状態」。待っても変わらない状態（見つからない等）は次の操作を決める字なので全部残し、名の側を省く。
// 待てば変わる状態（準備中）は、名の頭が半角 16 字分残る時だけ並べ、狭い所では名だけにする。
inline juce::String titleBeforeState (const juce::String& shown, const juce::Font& font, float width, bool stateLasts)
{
    const auto measure = [&font] (const juce::String& text) { return shownWidth (font, text, LabelPolicy::fixed); };
    const auto split = shown.lastIndexOf ("   ");
    if (width <= 0.0f || split <= 0 || measure (shown) <= width) return middleEllipsized (shown, font, width);
    const auto title = shown.substring (0, split).trimEnd(), state = shown.substring (split).trimStart();
    if (measure (title + "  " + state) <= width) return title + "  " + state;
    const auto room = width - measure ("  " + state);
    int kept = 0;
    for (int units = 0; kept < title.length() && units < (stateLasts ? 3 : 16); ++kept) units += title[kept] < 0x1100 ? 1 : 2;
    if (room >= measure (title.substring (0, kept) + juce::String::charToString (0x2026)))
        return middleEllipsized (title, font, room) + "  " + state;
    return stateLasts && measure (state) <= width ? state : middleEllipsized (title, font, width);
}
}

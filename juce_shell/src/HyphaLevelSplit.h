#pragma once

#include <algorithm>
#include <array>

// LEVEL の数字と図の割合（L-002、2026-12-23。利用者が調整できる形にし、
// 初めの形は「図を大きく」）。位置は 0（数字を大きく）〜1000（図を最大に）。4 つの形はこの上の定まった点で、
// 倍率を変えても同じ位置が同じ形になる。ここは数だけを扱い、測定・HOLD・履歴・対象には触れない。
namespace hypha::level_split
{
inline constexpr int numbersLargePosition = 0, standardPosition = 333, graphLargePosition = 667,
                     graphLargestPosition = 1000, defaultPosition = graphLargePosition;
inline constexpr std::array<int, 4> presets { numbersLargePosition, standardPosition,
                                              graphLargePosition, graphLargestPosition };
// 数字の面の下と図の枠の間（取っ手の通り道）。数字の段 0 の時は少し詰める。
inline constexpr int gap = 12, gapWithoutNumbers = 8, stripMinimum = 62, snapDistance = 8;

enum class Form { tiers, strip, line };

inline constexpr int clamped (int position) noexcept { return std::clamp (position, 0, 1000); }
inline int storedOrDefault (int value) noexcept { return value >= 0 && value <= 1000 ? value : defaultPosition; }

// C++17 の定数式でも使える、表示位置の四捨五入。負の半端も lround と同じく 0 から遠い側へ。
inline constexpr int roundLayout (double value) noexcept
{
    const auto whole = static_cast<int> (value);
    const auto fraction = value - whole;
    return whole + (fraction >= 0.5 ? 1 : fraction <= -0.5 ? -1 : 0);
}

// 数字の面の下に図のために残す高さ。300% より小さい窓の図は見出し 2 行・目盛り・枠で 102px 使うので、
// 線の区画が 40px 残るように取る（画面の実寸は LevelSplitHeightContract が全部の大きさで照らす）。
inline constexpr int graphReserve (bool inspection) noexcept { return inspection ? 92 : 142; }

// inspection は 300% 以上。200% の「数字を大きく」は標準と同じ高さにする（図が読めなくなるため）。
inline constexpr std::array<int, 4> presetHeights (int areaHeight, bool inspection) noexcept
{
    // 数字の段が入らないほど低い領域だけは、数字の 1 段（62px）を先に取る。
    const int largest = std::max ({ 0, areaHeight - graphReserve (inspection) - gap,
                                    std::min (stripMinimum, areaHeight - 92 - gap) });
    const int large = inspection ? std::max (164, roundLayout (areaHeight * 0.55)) : 112;
    return { std::min (large, largest), std::min (inspection ? 164 : 112, largest),
             std::min (inspection ? 86 : stripMinimum, largest), 0 };
}

// 位置から数字の面の高さ。1〜61 の高さは項目が入らないので、0 か 62 に寄せる。
inline constexpr int numbersHeight (int position, int areaHeight, bool inspection) noexcept
{
    const auto heights = presetHeights (areaHeight, inspection);
    const int at = clamped (position);
    std::size_t upper = 1;
    while (upper < 3 && at > presets[upper]) ++upper;
    const int from = presets[upper - 1], to = presets[upper];
    const int value = heights[upper - 1]
        + roundLayout (double (heights[upper] - heights[upper - 1]) * (at - from) / (to - from));
    if (value <= 0 || value >= stripMinimum) return std::max (0, value);
    return value < stripMinimum / 2 ? 0 : std::min (stripMinimum, heights[0]);
}

// 段と帯の切り替わりは 200% と 300% で同じ保存位置（145 と 100 はどちらも位置 417 で越える）。
inline constexpr int tiersMinimum (bool inspection) noexcept { return inspection ? 145 : 100; }
inline Form formFor (int numbers, bool inspection) noexcept
{
    return numbers <= 0 ? Form::line : numbers < tiersMinimum (inspection) ? Form::strip : Form::tiers;
}

inline int historyTop (int numbers) noexcept { return numbers > 0 ? numbers + gap : gapWithoutNumbers; }

// 取っ手を引いた高さから位置へ。4 つの形の近くでは吸い付く。
inline constexpr int positionForHeight (int numbers, int areaHeight, bool inspection) noexcept
{
    const auto heights = presetHeights (areaHeight, inspection);
    // 一番近い形へ。高さが同じ形（200% の数字を大きくと標準）は後ろの方。
    const auto distance = [numbers] (int height) { return height < numbers ? numbers - height : height - numbers; };
    std::size_t nearest = 0; // `near` は Windows の見出しの macro
    for (std::size_t i = 1; i < presets.size(); ++i)
        if (distance (heights[i]) <= distance (heights[nearest])) nearest = i;
    if (distance (heights[nearest]) <= snapDistance) return presets[nearest];
    if (numbers >= heights[0]) return presets[0];
    for (std::size_t upper = 1; upper < presets.size(); ++upper)
        if (numbers >= heights[upper] && heights[upper - 1] > heights[upper])
            return presets[upper - 1] + roundLayout (double (presets[upper] - presets[upper - 1])
                * (heights[upper - 1] - numbers) / (heights[upper - 1] - heights[upper]));
    return presets[3];
}

// 領域の上端から線の中央まで。
inline constexpr int topLine = gapWithoutNumbers / 2, firstStripLine = stripMinimum + gap / 2;
inline constexpr int dragLine (int position, int areaHeight, bool inspection) noexcept
{
    const int n = numbersHeight (position, areaHeight, inspection);
    return n == 0 ? topLine : n + gap / 2;
}

// 線は指に合わせて動かし、離したときの形は最も近い高さから選ぶ。
// 同じ線に重なる2形（200% の標準と数字を大きく）は、下端からさらに下へ引き分ける。
inline constexpr int positionForDrag (int start, int line, int areaHeight, bool inspection) noexcept
{
    const int origin = dragLine (start, areaHeight, inspection);
    if (line == origin) return start;
    const auto heights = presetHeights (areaHeight, inspection);
    const int least = std::min (heights[0], stripMinimum);
    const int first = least + gap / 2;
    int next = start;
    if (line < (topLine + first) / 2)
        next = graphLargestPosition;
    else if (heights[0] == heights[1] && line > heights[0] + gap / 2 + snapDistance)
        next = numbersLargePosition;
    else
        next = positionForHeight (std::max (least, line - gap / 2), areaHeight, inspection);

    // 吸着域内の中間位置からでも、引く向きと逆には動かさない。
    return line > origin ? std::min (start, next) : std::max (start, next);
}

// 上下の key: 隣の定まった形へ。direction は +1 で図が大きくなる。
inline int stepped (int position, int direction) noexcept
{
    if (direction > 0)
        for (const int p : presets) if (p > position) return p;
    if (direction < 0)
        for (int i = 3; i >= 0; --i) if (presets[std::size_t (i)] < position) return presets[std::size_t (i)];
    return clamped (position);
}
}

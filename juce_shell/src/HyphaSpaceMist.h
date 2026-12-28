#pragma once

#include <juce_graphics/juce_graphics.h>

#include "HyphaTheme.h"
#include "HyphaSpaceAppearance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// SPACE の広がりの図を「光の霧」で描く。測った標本を格子に貯め、なめらかな濃淡（密度）にする。
// 1 点ずつの丸は描かない。ぼかしの幅は、形の細い方の広がりから決める（細い線は細いまま、
// 広い雲は滑らかに）。色と透明度は密度だけで決まり、中心ほど明るく端は静かに消える。
namespace hypha::space_mist
{
inline constexpr int gridMaximum = 200;

struct Buffers
{
    std::vector<float> ink, halo, row;
    void reserve()
    {
        const auto cells = static_cast<std::size_t> (gridMaximum * gridMaximum);
        ink.reserve (cells); halo.reserve (cells); row.reserve (gridMaximum);
    }
};

// 表示の大きさ。直近の形の大きい所（reach = |M| + |S| = max(|L|, |R|)）が枠の 6〜7 割に
// なる段を選ぶ。段は 3 dB ごと。向きと形は変えない（全体を同じ倍率で大きくするだけ）。
// 大きくなった時はすぐ下げる。小さい状態が約 1.5 秒（画面の更新 90 回）続いたら、次の段へ
// 約 300 ms（18 回）かけて連続に上げる。
struct Scale
{
    static constexpr float fill = 0.75f, tooLarge = 0.78f, tooSmall = 0.48f;
    static constexpr int raiseAfter = 90, raiseOver = 18, steps = 12; // 1 〜 64 倍
    float zoom = 1.0f, target = 1.0f, from = 1.0f, peak = 0.0f, quietPeak = 0.0f;
    int quietTicks = 0, raiseTick = 0;
    bool primed = false;
    void reset() noexcept { *this = {}; }
    static float fitting (float reach) noexcept
    {
        float best = 1.0f;
        for (int step = 1; step <= steps; ++step)
        {
            const float next = std::exp2 (0.5f * static_cast<float> (step));
            if (reach * next > fill) break;
            best = next;
        }
        return best;
    }
    // 新しい標本が届いた時。大きくなった分はここで即座に下げる。
    void observe (float next) noexcept
    {
        peak = next;
        if (! (peak > 0.0f)) return; // 無音では段を動かさない
        if (! primed) { zoom = target = fitting (peak); primed = true; return; }
        if (peak * target > tooLarge) { target = fitting (peak); quietTicks = 0; }
        if (zoom > target || peak * zoom > tooLarge) zoom = target = fitting (peak);
    }
    // 画面の更新ごとに 1 回。倍率が動いた時は true。
    bool tick() noexcept
    {
        if (! primed) return false;
        // 上げる段は、小さい状態が続いた間の一番大きい所に合わせる（直後に下げ直さない）。
        if (! (peak > 0.0f) || peak * target >= tooSmall) { quietTicks = 0; quietPeak = 0.0f; }
        else
        {
            quietPeak = std::max (quietPeak, peak);
            if (++quietTicks >= raiseAfter)
            {
                if (fitting (quietPeak) > target) { from = zoom; target = fitting (quietPeak); raiseTick = 0; }
                quietTicks = 0; quietPeak = 0.0f;
            }
        }
        if (zoom >= target) return false;
        const float t = static_cast<float> (++raiseTick) / static_cast<float> (raiseOver);
        zoom = t >= 1.0f ? target : from * std::pow (target / from, t * t * (3.0f - 2.0f * t));
        return true;
    }
};

// 端の外れ値を除いた大きさ（上から 2% の所）。目に見える雲の端をここに合わせる。0.25 dB 刻みの度数で数え、確保はしない。
template <typename Samples>
float reachPeak (const Samples& samples) noexcept
{
    constexpr int binCount = 432; // −96 〜 +12 dBFS
    std::array<int, binCount> counts {};
    int total = 0;
    for (const auto& s : samples)
    {
        if (! std::isfinite (s.left) || ! std::isfinite (s.right)) continue;
        const float reach = std::max (std::abs (s.left), std::abs (s.right));
        if (reach < 1.0e-5f) continue;
        const int bin = juce::jlimit (0, binCount - 1, static_cast<int> ((20.0f * std::log10 (reach) + 96.0f) * 4.0f));
        ++counts[static_cast<std::size_t> (bin)]; ++total;
    }
    int above = total / 50;
    for (int bin = binCount - 1; bin >= 0 && total > 0; --bin)
    {
        above -= counts[static_cast<std::size_t> (bin)];
        if (above < 0) return std::pow (10.0f, (static_cast<float> (bin + 1) / 4.0f - 96.0f) / 20.0f);
    }
    return 0.0f;
}

// 半径が小数でもよい箱型の平均を 1 列にかける（3 回重ねると滑らかな山形になる）。
inline void boxLine (float* data, int side, int stride, float radius, float* row) noexcept
{
    const int whole = static_cast<int> (radius);
    const float part = radius - static_cast<float> (whole);
    const float norm = 1.0f / (static_cast<float> (2 * whole + 1) + 2.0f * part);
    for (int i = 0; i < side; ++i) row[i] = data[i * stride];
    const auto at = [row, side] (int i) { return i >= 0 && i < side ? row[i] : 0.0f; };
    float sum = 0.0f;
    for (int i = -whole; i <= whole; ++i) sum += at (i);
    for (int i = 0; i < side; ++i)
    {
        data[i * stride] = std::max (0.0f, (sum + part * (at (i - whole - 1) + at (i + whole + 1))) * norm);
        sum += at (i + whole + 1) - at (i - whole);
    }
}

inline void blur (std::vector<float>& data, int side, float radius, std::vector<float>& row)
{
    row.assign (static_cast<std::size_t> (side), 0.0f);
    for (int pass = 0; pass < 3; ++pass)
    {
        for (int y = 0; y < side; ++y) boxLine (data.data() + y * side, side, 1, radius, row.data());
        for (int x = 0; x < side; ++x) boxLine (data.data() + x, side, side, radius, row.data());
    }
}

// 貯めた形の細い方の広がり（格子の数）。
inline float minorSpread (const std::vector<float>& ink, int side) noexcept
{
    double n = 0, sx = 0, sy = 0, xx = 0, yy = 0, xy = 0;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            const double w = ink[static_cast<std::size_t> (y * side + x)];
            if (w <= 0.0) continue;
            n += w; sx += w * x; sy += w * y; xx += w * x * x; yy += w * y * y; xy += w * x * y;
        }
    if (n <= 0.0) return 0.0f;
    const double a = xx / n - (sx / n) * (sx / n), c = yy / n - (sy / n) * (sy / n);
    const double b = xy / n - (sx / n) * (sy / n);
    const double minor = 0.5 * (a + c) - std::sqrt (0.25 * (a - c) * (a - c) + b * b);
    return static_cast<float> (std::sqrt (std::max (0.0, minor)));
}

inline juce::Colour tone (float amount)
{
    return amount < 0.6f
        ? COL_SPECTRUM_POST.interpolatedWith (COL_FLORA_BR, amount / 0.6f * 0.55f)
        : COL_SPECTRUM_POST.interpolatedWith (COL_FLORA_BR, 0.55f)
              .interpolatedWith (juce::Colours::white, (amount - 0.6f) * 1.5f);
}

// buffers.ink（side × side）を霧にして raster（side × side、ARGB）へ書く。
inline void render (Buffers& buffers, juce::Image& raster)
{
    const int side = raster.getWidth();
    const float extent = static_cast<float> (side);
    const float radius = juce::jlimit (extent / 100.0f, extent / 32.0f, 0.32f * minorSpread (buffers.ink, side));
    blur (buffers.ink, side, radius, buffers.row);
    buffers.halo = buffers.ink;
    blur (buffers.halo, side, radius * 2.4f, buffers.row);
    float peak = 0.0f;
    for (std::size_t i = 0; i < buffers.ink.size(); ++i)
    {
        buffers.ink[i] = 0.75f * buffers.ink[i] + 0.6f * buffers.halo[i];
        peak = std::max (peak, buffers.ink[i]);
    }
    // 乗算済みの色を小数のまま持ち、8 bit へ丸める時に固定の 4×4 の格子で散らす（差は 1/255 未満。
    // 毎枚同じ模様なので、ちらつかない）。暗い端の段差の縁を消す。
    struct Ink { float a, r, g, b; };
    Ink palette[512];
    for (int i = 0; i < 512; ++i)
    {
        // 色は中心へ向けて明るくなり続ける。透明度は端の傾きが 0 の S 字。
        const float density = static_cast<float> (i) / 511.0f, a = std::pow (density, 0.40f);
        const float alpha = 0.95f * a * a * (3.0f - 2.0f * a);
        const auto colour = tone (std::pow (density, 0.75f));
        palette[i] = { 255.0f * alpha, (float) colour.getRed() * alpha,
                       (float) colour.getGreen() * alpha, (float) colour.getBlue() * alpha };
    }
    static constexpr int lattice[4][4] { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    const float scale = peak > 0.0f ? 511.0f / peak : 0.0f;
    juce::Image::BitmapData data (raster, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < side; ++y)
    {
        auto* line = reinterpret_cast<juce::PixelARGB*> (data.getLinePointer (y));
        for (int x = 0; x < side; ++x)
        {
            const auto& ink = palette[juce::jlimit (0, 511,
                static_cast<int> (buffers.ink[static_cast<std::size_t> (y * side + x)] * scale + 0.5f))];
            const float offset = (static_cast<float> (lattice[y & 3][x & 3]) + 0.5f) / 16.0f;
            const auto byte = [offset] (float value) { return static_cast<juce::uint8> (value + offset); };
            line[x].setARGB (byte (ink.a), byte (ink.r), byte (ink.g), byte (ink.b));
        }
    }
}
}

#pragma once
#include <cmath>
#include <optional>
namespace hypha::measure_face
{
inline constexpr bool loadReportable(unsigned proven) noexcept { return proven >= 80; }
inline constexpr bool loadTailIsP99(unsigned observed) noexcept { return observed >= 100; }
// The statistic is elapsed wall time, including any intervening work.
// Nonfinite duration or block denominator is never displayed as zero.
inline std::optional<double> elapsedBlockPercent(double milliseconds,double frames,double rate) noexcept
{
    if(!std::isfinite(milliseconds)||milliseconds<=0.||!std::isfinite(frames)||frames<1.
       ||std::floor(frames)!=frames||!std::isfinite(rate)||rate<8000.||rate>384000.)return {};
    const auto v=milliseconds*rate/(10.*frames);
    return std::isfinite(v)?std::optional<double>(v):std::nullopt;
}
}

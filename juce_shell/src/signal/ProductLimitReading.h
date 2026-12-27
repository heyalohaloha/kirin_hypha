#pragma once
#include <cmath>
#include <optional>
namespace hypha::signal_product::limit_reading
{
// Standalone tone receipts carry the bound in value and leave levels[0][0] at 0.
// A point read back with the source tone's own bound carries it in levels[0][0].
// A 0 sentinel is not a measured dB value.
constexpr double toneBound (double value, double source) noexcept { return source < 0.0 ? source : value; }
inline std::optional<double> upperTenths (double bound) noexcept
{
    if (! std::isfinite (bound) || bound >= 0.0) return {};
    auto units = std::ceil (bound * 10.0);
    if (! std::isfinite (units)) return {};
    if (std::fma (bound, 10.0, -units) > 0.0) units += 1.0;
    return units == 0.0 ? 0.0 : units / 10.0;
}
constexpr bool isBound (unsigned qualifier) noexcept { return qualifier == 3; }
constexpr bool noSingle (unsigned qualifier) noexcept
{ return qualifier >= 5 && qualifier <= 8; }
}

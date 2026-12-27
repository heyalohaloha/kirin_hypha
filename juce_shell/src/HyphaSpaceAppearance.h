#pragma once

#include <cstdint>

namespace hypha::space_appearance
{
// The density image already carries its own opacity. Do not multiply it by
// the translucent ink the physical axes left in the graphics context.
inline constexpr float densityImageOpacity = 1.0f;
inline constexpr float physicalOutlineOpacity = 0.23f;

// 一般の vectorscope と同じく、L だけの音は左上、R だけの音は右上、共通の音は上下へ伸びる。
// 横の座標は sideSign × (L − R) / 2。公開の 3 秒 field（L が右）は描く時に左右を返す。
inline constexpr float sideSign = -1.0f;

inline constexpr float edgeTickLength (float span) noexcept
{
    if (span <= 0.0f) return 0.0f;
    return span * 0.2f < 6.0f ? span * 0.2f : 6.0f;
}
}

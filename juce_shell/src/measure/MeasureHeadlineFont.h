#pragma once
#include <cmath>
namespace hypha::measure_face
{
// Increase a title only when the existing cell has room. No weight,
// graph area, row height, or label text changes.
inline float measuredHeadlineTitleSize(int logicalWidth,int logicalHeight,
                                      int cellWidth,int cellHeight,float widthAt15) noexcept
{
    return logicalWidth >= 900 && logicalHeight >= 600 && cellHeight >= 18
        && cellWidth > 0 && std::isfinite(widthAt15) && widthAt15 >= 0.f
        && widthAt15 <= float(cellWidth) ? 15.f : 13.f;
}
}

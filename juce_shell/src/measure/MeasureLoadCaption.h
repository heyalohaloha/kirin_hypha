#pragma once
namespace hypha::measure_face
{
enum class MeasureLoadCaption { none, compact, full };
inline constexpr const char* measureLoadFallbackKey (bool observed) noexcept
{
    return observed ? "PRE to POST time" : "PRE and POST ran separately, so the time cannot be compared.";
}
inline MeasureLoadCaption measureLoadCaption (bool observed, int room, float longText, float shortText) noexcept
{
    if (! observed || room <= 0) return MeasureLoadCaption::none;
    if (longText > 0.f && longText <= float (room)) return MeasureLoadCaption::full;
    if (shortText > 0.f && shortText <= float (room)) return MeasureLoadCaption::compact;
    return MeasureLoadCaption::none;
}
}

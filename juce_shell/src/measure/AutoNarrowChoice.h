#pragma once
namespace hypha::measure_face::auto_narrow
{
constexpr bool choiceInMenu (bool autoVisible, bool busy, int inlineWidth, bool resumable = false) noexcept
{
    // A wide inline button has just two states after an interruption; the menu
    // must still offer QUICK, FULL and, when applicable, Resume without starting.
    return autoVisible && ! busy && (inlineWidth == 0 || resumable);
}
enum class Time { none, plan, current, updating };
constexpr Time timing (bool running, int estimate, int measured, int plan) noexcept
{
    if (! running) return Time::none;
    if (estimate > 0) return Time::current;
    return measured == 0 && plan > 0 ? Time::plan : Time::updating;
}
// Exact start/stop and safety gate are not part of this presentation helper.
constexpr bool fitTime (int width, float textWidth) noexcept
{
    return width >= textWidth;
}
}

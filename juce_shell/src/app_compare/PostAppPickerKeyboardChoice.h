#pragma once

namespace hypha::app_compare
{
// Presentation only. A highlighted item does not select a source, grant
// capture, or authorize audio. Existing menu results own those transitions.
struct AppPickerKeyboardChoice
{
    int first = 0, firstActive = 0;
    constexpr void offer (int id, bool active) noexcept
    {
        if (id <= 0) return;
        if (first == 0) first = id;
        if (active && firstActive == 0) firstActive = id;
    }
    constexpr int highlight() const noexcept { return firstActive ? firstActive : first; }
};
}

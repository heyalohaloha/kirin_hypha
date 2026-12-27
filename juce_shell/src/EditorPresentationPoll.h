#pragma once
namespace hypha::editor_presentation
{
// A retained hidden editor is not a data producer. Some native hosts do not
// send the visibility event, so retain the lightweight detection tick.
constexpr int intervalMs (bool showing, int visibleHz) noexcept
{
    if (visibleHz <= 0) return 0;
    const auto visibleMs = visibleHz < 1000 ? 1000 / visibleHz : 1;
    return showing || visibleMs >= 80 ? visibleMs : 80;
}
}

#pragma once
#include <algorithm>

namespace hypha::measure_face
{
// Pure logical-pixel accounting; the view supplies the exact displayed font widths.
struct SignalDoneSlots { int saveX {}, saveWidth {}, planX {}, planWidth {}, headerWidth {}; };
constexpr SignalDoneSlots signalDoneSlots (int available, int modes, int leading, int companion,
                                            int heading, int save, int plan, bool showPlan)
{
    SignalDoneSlots out;
    const int right = std::max (0, available - modes - companion);
    if (save > 0)
    {
        if (right - leading >= save)
        {
            out.saveX = leading;
            out.saveWidth = save;
        }
        else
            out.headerWidth = std::min (heading, save);
    }
    const int left = leading + out.saveWidth;
    if (showPlan && out.headerWidth == 0 && right - left >= plan)
    {
        out.planX = left;
        out.planWidth = plan;
    }
    return out;
}
struct SignalBottomSizes { int repeat {}, lock {}, toggle {}; bool split {}; };
constexpr SignalBottomSizes signalBottomSizes (int available, int repeat, int lock, int toggle)
{
    // Preserve all offered actions; only unused lock/toggle padding yields to Confirm.
    lock = std::min (lock, std::max (0, available));
    toggle = std::min (toggle, std::max (0, available - lock));
    const bool split = repeat + lock + toggle > available;
    repeat = std::min (repeat, std::max (0, available - (split ? 0 : lock + toggle)));
    return { repeat, lock, toggle, split };
}
}

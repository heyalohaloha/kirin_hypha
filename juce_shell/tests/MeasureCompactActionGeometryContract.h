#pragma once

namespace hypha::measure_face::compact_action_test
{
inline bool noWidthCliff() noexcept
{
    int previousRun = 0;
    for (int available = 240; available <= 884; ++available)
    {
        const auto actions = signalActionWidth (available);
        const auto modes = modeControlWidth (available);
        if (actions < 96 || actions + modes > available || modes < 144 || modes > 210)
            return false;
        const AutoActionStrip row ({ 0, 0, available - modes, 26 }, false);
        if (row.run.getWidth() < previousRun || (available >= 324 && row.run.getWidth() < 128)
            || signalPlanUsesHeader (available) != (available < 398))
            return false;
        previousRun = row.run.getWidth();
    }
    return true;
}
}

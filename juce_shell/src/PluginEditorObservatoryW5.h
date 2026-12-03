#pragma once

inline void refreshObservatoryW5 (hypha::observatory::View& view, KirinHyphaProcessorBase& processor,
                                 const KirinObservatoryFrame& frame, bool frameUsable, bool watchBase)
{
    KirinW5LevelDelta w5 {};
    const bool w5Ready = frameUsable && !watchBase && view.w5LevelVisible()
        && processor.pollW5LevelDelta (frame, w5);
    view.setW5Level (frame, w5Ready ? &w5 : nullptr);
}

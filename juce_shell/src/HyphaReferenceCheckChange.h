#pragma once

#include "HyphaLanguage.h"

namespace hypha::reference_ui
{
struct CheckChangeNotice
{
    juce::String previousSong, newSong, checkId;
    double startedMs = 0.0;

    void clear() { *this = {}; }

    bool shows (const juce::String& currentCheck, double nowMs) const noexcept
    {
        const auto elapsed = nowMs - startedMs;
        return newSong.isNotEmpty() && checkId == currentCheck && elapsed >= 0.0 && elapsed <= 6000.0;
    }

    juce::String text() const
    {
        if (previousSong.isNotEmpty() && previousSong == newSong)
            return i18n::tr ("This Check compares %1").replace ("%1", newSong);
        return previousSong.isEmpty() ? i18n::tr ("This Check has another song; C now uses %1").replace ("%1", newSong)
            : i18n::tr ("%1 is not in this Check; C now uses %2").replace ("%2", newSong).replace ("%1", previousSong);
    }
};
}

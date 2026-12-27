#pragma once
#include "AutoCurrentItemText.h"
#include <optional>
#include <string_view>

namespace hypha::measure_face::current_item
{
struct Announcement
{
    std::string_view label;
    std::uint64_t eventRun, eventStage;
    unsigned eventOrdinal;
};

// Optional accessibility presentation on the message thread. Not a queue:
// the current, confirmed point is considered again only when polled from a
// real listener context. Loss of proof, or turning announcements off, never
// preserves a voice event for later. It neither changes nor starts a run.
class AnnouncementClock
{
public:

    void hidden() noexcept { lastLabel = {}; } // preserve the 60-second clock
    std::optional<Announcement> select (Observation input, Phase phase,
        std::uint64_t run, std::uint64_t stage, unsigned ordinal,
        std::uint64_t monotonicMs, bool announcing, bool japanese) noexcept
    {
        if (! announcing) return {};
        const auto* name = currentName (input, phase, run, stage, ordinal);
        if (! name) return {};
        if (lastTime && (monotonicMs < *lastTime || monotonicMs - *lastTime < quietMs))
            return {};
        const std::string_view label = japanese ? name->ja : name->en;
        if ((lastRun == run && lastStage == stage && lastOrdinal == ordinal) || lastLabel == label)
            return {};
        lastLabel = label;
        lastTime = monotonicMs;
        lastRun = run; lastStage = stage; lastOrdinal = ordinal;
        return Announcement { japanese ? name->ja : name->en, run, stage, ordinal };
    }

private:
    static constexpr std::uint64_t quietMs = 60'000;
    std::optional<std::uint64_t> lastTime;
    std::string_view lastLabel;
    std::uint64_t lastRun {}, lastStage {};
    unsigned lastOrdinal {};
};
}

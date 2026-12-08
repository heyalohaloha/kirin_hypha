#pragma once
#include <juce_core/juce_core.h>
#include <cstdint>

namespace hypha::reference_audition
{
inline constexpr auto versionLevelUnavailable = "reference_version_level_unavailable";

// A transient, explicit next-play intent. Never saved with the DAW session or library choices.
struct PendingAuditionView
{
    static constexpr double pageNoticeSeconds = 3.0;
    enum class Stage { none, play, checking, level, sourceChanged, safetyChanged, startFailed,
                       sourceLevelUnavailable };
    int slot = 0;
    Stage stage = Stage::none;
    juce::String reasonCode {}; // Preserve the reason at the stop, even if the next snapshot is ready.
    std::uint64_t intentId = 0;
    bool waitingOutsideVersion() const noexcept
    { return slot == 1 && waiting() && reasonCode == "reference_resume_outside_version"; }
    bool waiting() const noexcept
    {
        return slot != 0 && (stage == Stage::play || stage == Stage::checking || stage == Stage::level);
    }
};
}

#pragma once
#include "ReferenceReadPermission.h"
#include <array>
#include <cstdint>
#include <optional>

namespace hypha::reference_audition
{
inline constexpr auto versionLevelUnavailable = "reference_version_level_unavailable";

// Which refusal an answer was for: the role's choice, and which time macOS said no to that song.
struct RefusalMark
{
    std::uint64_t choice = 0, episode = 0;
    bool operator== (const RefusalMark& o) const noexcept { return choice == o.choice && episode == o.episode; }
    bool operator!= (const RefusalMark& o) const noexcept { return ! (*this == o); }
};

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
    std::optional<RefusalMark> answered {}; // Taken when the answer is made, never later.
    bool endedWait = false; // the refusal ended something that waited or sounded, not only a press made during it
    bool blind = false;     // the press was BLIND's, not V's
    bool waitingOutsideVersion() const noexcept
    { return slot == 1 && waiting() && reasonCode == "reference_resume_outside_version"; }
    bool waiting() const noexcept
    {
        return slot != 0 && (stage == Stage::play || stage == Stage::checking || stage == Stage::level);
    }
    // "Allow the DAW" ends with macOS's refusal. The press it answered is not brought back.
    bool refused() const noexcept
    { return slot >= 1 && slot <= 3 && ! waiting() && reasonCode == sourceReadBlocked; }
    // Shown because of a refusal, also after it is over ("press it again").
    bool answersRefusal() const noexcept
    { return refused() || (slot >= 1 && slot <= 3 && ! waiting() && answered && reasonCode == sourceReadInterrupted); }
    // This refusal (mark) was already answered here, and had ended something.
    bool ended (int role, const RefusalMark& mark, bool forBlind) const noexcept
    { return slot == role && ! waiting() && endedWait && blind == forBlind && answered && *answered == mark; }
    // stands: the role is still refused; now: what an answer made at this moment would carry. When the refusal is over,
    // what it had ended still deserves a word: nothing plays by itself, the same button does. Another choice or another
    // refusal ends the answer.
    void follow (bool stands, const RefusalMark& now)
    {
        if (! answered || answered->choice != now.choice || (! stands && ! endedWait)
            || (stands && (*answered != now || reasonCode == sourceReadInterrupted))) *this = {};
        else if (! stands) reasonCode = sourceReadInterrupted;
    }
};
}

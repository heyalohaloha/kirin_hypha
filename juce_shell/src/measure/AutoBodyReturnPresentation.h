#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

namespace hypha::measure_face
{
enum class AutoBodyPcmEvidence { unobserved, confirmedNone, observed };

// Ordinary evidence already attributed to this body attempt. A missing row,
// a control acknowledgement, and an isolation/output fence are not samples.
constexpr AutoBodyPcmEvidence classifyAutoBodyPcm (bool sameBodyAttempt,
    std::optional<std::uint64_t> frames, bool observationClosed) noexcept
{
    if (!sameBodyAttempt || !frames) return AutoBodyPcmEvidence::unobserved;
    if (*frames != 0) return AutoBodyPcmEvidence::observed;
    return observationClosed ? AutoBodyPcmEvidence::confirmedNone : AutoBodyPcmEvidence::unobserved;
}

class AutoBodyReturnPresentation
{
public:
    struct View
    {
        std::uint64_t run, revision;
        bool hasResult, preparation, explicitFirstCheck, offeredBody, stopReason = false;
    };

    void clear() noexcept { *this = {}; }
    void acceptedLocalBody (std::uint64_t mode, const View& prior) noexcept
    {
        clear();
        if (!prior.offeredBody || prior.hasResult || !prior.revision) return;
        accepted_ = true;
        mode_ = mode;
        run_ = prior.run;
        revision_ = prior.revision;
    }

    // Never grants start or access, never decides an export, never claims
    // whether PCM ran. It only labels an abandoned visible blank result.
    bool observe (std::uint64_t mode, const View& v) noexcept
    {
        if (!accepted_) return false;
        if (mode != mode_ || v.run != run_) { clear(); return false; }
        if (v.revision <= revision_) return false;
        revision_ = v.revision;
        if (v.hasResult) { clear(); return false; }
        if (!show_ && v.preparation && v.explicitFirstCheck)
        {
            show_ = true;
            return true;
        }
        return false;
    }
    bool showing() const noexcept { return show_; }
    // The note about the abandoned run waits while the screen has a present
    // reason to stop, or another run stage, to tell.
    bool showing (const View& now) const noexcept { return show_ && now.preparation && !now.stopReason; }

    static constexpr bool firstCheck (std::string_view status) noexcept
    {
        constexpr std::string_view suffix = " -60 dBFS";
        return status.size() > suffix.size() && status.substr (0, 6) == "PRESS "
            && status.substr (status.size() - suffix.size()) == suffix;
    }
private:
    std::uint64_t mode_ {}, run_ {}, revision_ {};
    bool accepted_ = false, show_ = false;
};
}

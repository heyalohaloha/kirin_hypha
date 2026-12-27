#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hypha::measure_face
{
// Message-thread presentation only. The native list gives the planned time of
// the items not finished yet; what this run has really taken so far corrects
// it. A missed or repeated publication therefore cannot hide the time left, and
// nothing here can make a result, modify a plan or arm REPEAT.
class AutoMeasuredEta
{
public:
    void observe (std::uint64_t run, double plannedLeftMs, double nowMs) noexcept
    {
        if (run != run_) { *this = {}; run_ = run; }
        if (! run || ! std::isfinite (nowMs) || nowMs < lastMs_ || ! std::isfinite (plannedLeftMs) || plannedLeftMs <= 0.0
            || plannedLeftMs > static_cast<double>(UINT32_MAX))
        {
            leftMs_ = 0.0;
            shown_ = 0;
            staleLastMinute_ = false;
            return;
        }
        lastMs_ = nowMs;
        if (planned_ <= 0.0) { start_ = plannedLeftMs; startMs_ = nowMs; }
        if (planned_ > 0.0 && plannedLeftMs > planned_) start_ += plannedLeftMs - planned_; // items were added
        if (plannedLeftMs != planned_) { planned_ = plannedLeftMs; changedMs_ = nowMs; }
        const double done = start_ - planned_, spent = changedMs_ - startMs_;
        // Little evidence may correct the plan only a little. One slow first item (the
        // sync after a continued list) once turned a 4 minute rest into "13 min".
        const double most = std::min (4.0, 1.0 + done / 60000.0);
        const double pace = done >= 20000.0 && spent > 0.0 ? std::clamp (spent / done, 0.5, most) : 1.0;
        // Count down inside a long item, without promising past it.
        const double unchangedMs = nowMs - changedMs_;
        leftMs_ = std::max (1.0, planned_ * pace - std::min (unchangedMs, 45000.0));
        // The bounded between-item clock has no more evidence to count down.
        // In the last minute use the existing updating face rather than hold a
        // possibly stale deadline. A new planned tail or a new run clears it.
        staleLastMinute_ = unchangedMs > 45000.0 && leftMs_ < 60000.0;
        const int minutes = static_cast<int> (std::ceil (leftMs_ / 60000.0));
        // The number may fall at once; it rises only for a real change, not for jitter.
        if (shown_ == 0 || minutes < shown_ || leftMs_ > (shown_ + 1) * 60000.0) shown_ = minutes;
    }

    // This is the stabilised bucket, not an exact less-than-minute test.
    int minutes() const noexcept { return shown_; }
    int presentationMinutes() const noexcept { return staleLastMinute_ ? 0 : shown_; }

    bool strictlyUnderOneMinute() const noexcept { return shown_ > 0 && leftMs_ > 0.0 && leftMs_ < 60000.0; }
    int displayMinutes() const noexcept
    {
        // The one-minute badge must not remain below a known rise past 60 s.
        // Other stabilised buckets keep their existing anti-jitter behavior.
        return shown_ == 1 && leftMs_ > 60000.0 ? 2 : shown_;
    }

    bool exceedsNominalPlanMinutes (int minutes) const noexcept
    {
        return shown_ > 0 && minutes > 0 && leftMs_ > static_cast<double> (minutes) * 60000.0;
    }

private:
    std::uint64_t run_ {};
    double planned_ {}, start_ {}, startMs_ {}, changedMs_ {}, lastMs_ {}, leftMs_ {};
    int shown_ {};
    bool staleLastMinute_ {};
};
}

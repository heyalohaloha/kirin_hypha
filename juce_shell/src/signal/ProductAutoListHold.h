#pragma once
#include "ProductSignalTypes.h"

namespace hypha::signal_product
{
// SIGNAL reports through the same snapshot as AUTO. While it plans or measures,
// the AUTO list keeps its points and its file; only the stage and the status
// line are lent out, and they return unchanged with the AUTO page.
class AutoListHold
{
public:
    using Stage = measure_face::SessionStage;
    bool holds (const measure_face::AutoSnapshot& list) const noexcept { return run_ != 0 && run_ == list.run; }
    Stage stageOf (const measure_face::AutoSnapshot& list) const noexcept { return holds (list) ? stage_ : list.stage; }
    void lend (measure_face::AutoSnapshot& list)
    {
        if (! list.run) return;
        if (! holds (list))
        {
            run_ = list.run;
            // A list that had not finished cannot still be running under SIGNAL.
            const bool finished = list.stage == Stage::complete;
            stage_ = finished ? Stage::complete : Stage::stopped;
            status_ = finished ? list.status : juce::String();
        }
        list.stage = Stage::idle;
        list.status.clear();
    }
    bool giveBack (measure_face::AutoSnapshot& list)
    {
        const bool mine = holds (list);
        if (mine) { list.stage = stage_; list.status = status_; }
        clear();
        return mine;
    }
    void clear() { run_ = 0; stage_ = Stage::idle; status_.clear(); }

private:
    std::uint64_t run_ {};
    Stage stage_ { Stage::idle };
    juce::String status_;
};

// The view refuses a plan that names a list it does not have, and would then
// wait for ever. Such a plan starts again as one of the user's own.
inline void dropMissingOrigin (const measure_face::AutoSnapshot& list, measure_face::SignalSelection& plan)
{
    if (! plan.origin.valid() || list.lookup (plan.origin) != nullptr) return;
    plan.origin = {};
    plan.locked = false;
}
}

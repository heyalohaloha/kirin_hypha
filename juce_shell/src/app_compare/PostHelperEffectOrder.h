#pragma once

#include "PostHelperLifecycle.h"
#include <cstdint>

namespace hypha::app_compare
{
// The processor calls this only on its control thread. Native launch,
// channel IO and child collection must be scheduled by the owner, never
// performed on the audio callback. Control requests are tied to one epoch.
template<class Owner>
bool dispatchPostHelperEffect(Owner& owner, std::uint64_t epoch,
                              PostHelperLifecycle::Outcome effect) noexcept
{
    using Control = PostHelperLifecycle;
    using Phase = Control::Phase;
    if (effect.actions == Control::noAction)
        return true;
    if (epoch == 0)
        return false;
    if (effect.actions == (Control::restoreA | Control::retire) && effect.phase == Phase::retiring)
    {
        owner.disarmE(epoch);              // don't wait on the worker to stop output
        return owner.scheduleRetire(epoch);
    }
    if (effect.actions == Control::launch && effect.phase == Phase::starting)
        return owner.scheduleLaunch(epoch);
    if (effect.actions == Control::choose && effect.phase == Phase::choosing)
        return owner.publishChooserReady(epoch);
    if (effect.actions == Control::prepare && effect.phase == Phase::preparing)
        return owner.scheduleChosenSource(epoch);
    if (effect.actions == Control::allowE && effect.phase == Phase::armed)
        return owner.enableEForCurrentEpoch(epoch);
    return false;
}
}

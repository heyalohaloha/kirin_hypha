#pragma once

#include "HyphaAbsoluteComponent.h"
#include "HyphaSpectrumComponent.h"

namespace hypha::absolute_run
{
// Deliver a completed point first, then arm the successor at the original completion time.
// The successor also fences repeated editor reads of this same publication.
inline void present (AbsoluteComponent& view, const KirinAbsoluteBatch& batch,
                     KirinAbsoluteHandoff timing, double now)
{
    const auto completed = now - timing.age_ms;
    view.setBatchAt (batch, completed, timing.waiting_run != 0);
    if (! timing.waiting_run) return;
    KirinAbsoluteBatch empty {};
    empty.latest.status = KIRIN_SPECTRUM_WARMING_UP;
    empty.reserved = timing.waiting_run;
    view.setBatchAt (empty, completed);
    view.presentationTickAt (now);
}

inline void present (SpectrumComponent& view, const KirinPsbView& frame,
                     KirinAbsoluteHandoff timing, double now)
{
    const auto completed = now - timing.age_ms;
    view.setPsbSnapshotAt (frame, completed);
    if (! timing.waiting_run) return;
    KirinPsbView empty {};
    empty.status = KIRIN_SPECTRUM_WARMING_UP;
    empty.reserved = timing.waiting_run;
    view.setPsbSnapshotAt (empty, completed);
    if (timing.age_ms >= 700.0) view.setPsbSnapshotAt (empty, now);
}
}

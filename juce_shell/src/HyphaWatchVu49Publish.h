#pragma once
#include "HyphaVu49SampleCheckpoints.h"
#include "kirin_hypha_watch_metadata.h"

namespace hypha::hybrid_vu
{
inline void publishWatchVu49 (const KirinHypha* handle, const Vu49SampleCheckpoints* block) noexcept
{
    static_assert (Vu49SampleCheckpoints::count == KIRIN_HYPHA_VU_CHECKPOINT_COUNT);
    static_assert (sizeof (decltype (Vu49SampleCheckpoints::points)) == sizeof (KirinWatchVu49Points));
    static_assert (sizeof (decltype (Vu49SampleCheckpoints::end)) == sizeof (KirinWatchVu49End));
    if (block == nullptr || !block->valid)
    {
        kirin_hypha_watch_vu_publish_checkpoints (handle, 0, 0, 0, 0, 0, 0, nullptr, nullptr);
        return;
    }
    kirin_hypha_watch_vu_publish_checkpoints (handle, block->generation, block->renderCallbackNanos,
        block->firstFrame, static_cast<std::uint32_t> (block->frames), static_cast<std::uint32_t> (block->rate),
        static_cast<std::uint8_t> (block->channels),
        reinterpret_cast<const KirinWatchVu49Points*> (block->points.data()),
        reinterpret_cast<const KirinWatchVu49End*> (block->end.data()));
}
}

#pragma once
#include "HyphaAfterTailWait.h"

// Native Rust static library is the sole source of the compile-time policy.
extern "C" bool kirin_hypha_native_keep_starts_enabled();

namespace hypha::keep_release
{
// Temporary release policy for new Keep actions, not a license or recording capability.
inline bool newStartsEnabled() noexcept { return kirin_hypha_native_keep_starts_enabled(); }
constexpr bool isStartAction (int result) noexcept { return result == 1 || result == 4; }

inline bool skipAfterTail (hypha::live_compare_ui::AfterTailWait& queued)
{
    using hypha::live_compare_ui::AfterTail;
    if (queued.action == AfterTail::none) return true;
    if (newStartsEnabled() || (queued.action != AfterTail::keepPair && queued.action != AfterTail::keepAll))
        return false;
    queued = {};
    return true;
}
}

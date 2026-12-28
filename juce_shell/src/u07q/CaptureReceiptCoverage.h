#pragma once
#include "../HyphaSignalNativeReceipts.h"
#include <vector>

namespace hypha::u07q::capture_receipt
{
namespace native = signal_measure::native_receipts;
enum class State { valid, preMissingOrDisjoint, noPrecedingClear, postGap, captureWithoutExactClear };
struct Coverage
{
    State state = State::preMissingOrDisjoint;
    std::int64_t firstPre = 0, endPre = 0, endPost = 0;
    std::int64_t missingFrames() const noexcept
    {
        if (state != State::postGap && state != State::captureWithoutExactClear) return 0;
        return endPre - (endPost < firstPre ? firstPre : endPost);
    }
};
inline const char* label (State s) noexcept
{
    switch (s)
    {
        case State::valid: return "covered";
        case State::preMissingOrDisjoint: return "pre_missing_or_disjoint";
        case State::noPrecedingClear: return "no_preceding_exact_post_clear";
        case State::postGap: return "post_receipt_gap";
        case State::captureWithoutExactClear: return "post_capture_without_exact_clear";
    }
    return "unknown";
}
inline Coverage evaluate (const std::vector<native::Receipt>& trace, const native::Binding& binding,
                          std::uint64_t pressed, std::uint64_t released) noexcept
{
    using E = native::Event;
    Coverage result;
    if (pressed == 0 || released <= pressed) return result;
    bool pre = false;
    for (const auto& r : trace)
    {
        if (r.event != E::preWrote) continue;
        if (! binding.includes (r) || ! r.exact (native::Producer::pre)
            || r.tickNanos <= pressed || r.tickNanos >= released
            || (pre && r.position != result.endPre)) return result;
        if (! pre) result.firstPre = r.position;
        pre = true;
        result.endPre = r.position + r.written;
    }
    if (! pre) return result;

    result.state = State::noPrecedingClear;
    bool anchor = false;
    for (const auto& r : trace)
    {
        if (r.event != E::postClearAndCaptured) continue;
        if (! binding.includes (r) || ! r.exact (native::Producer::post)) continue;
        if (! anchor)
        {
            if (r.position >= result.firstPre) return result;
            result.endPost = r.position;
            anchor = true;
        }
        if (r.position != result.endPost) break;
        result.endPost += r.frames;
    }
    if (! anchor) return result;
    if (result.endPost >= result.endPre)
    {
        result.state = State::valid;
        return result;
    }
    result.state = State::postGap;
    for (const auto& r : trace)
        if (r.event == E::postCaptured && binding.includes (r) && r.exact (native::Producer::post)
            && r.position <= result.endPost && r.position + r.frames > result.endPost)
        {
            result.state = State::captureWithoutExactClear;
            break;
        }
    return result;
}
}

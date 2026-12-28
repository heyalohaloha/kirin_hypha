#pragma once
#include "HyphaVuNeedleMotion.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace hypha::hybrid_vu
{
// Temporary producer storage only. No heap allocation, wait, clock read, or IO.
// A real operating-system/DAW presented-frame observation belongs to the non-RT owner.
struct Vu49SampleCheckpoints
{
    static constexpr int count = 49;
    std::array<std::array<std::int32_t, 5>, count> points {};
    std::array<std::int32_t, 4> end {};
    std::uint64_t generation = 0, renderCallbackNanos = 0, firstFrame = 0;
    int rate = 0, frames = 0, channels = 0, used = 0;
    bool valid = false;

    void begin (int r, int n, int ch, std::int64_t first, std::uint64_t observation,
                std::uint64_t epoch) noexcept
    {
        rate = r; frames = n; channels = ch; used = 0;
        generation = epoch; renderCallbackNanos = observation;
        firstFrame = first >= 0 ? static_cast<std::uint64_t> (first) : 0;
        valid = (r == 44100 || r == 48000 || r == 96000)
             && (n == 16384 || n == 32768)
             && (ch == 1 || ch == 2) && first >= 0
             && first <= std::numeric_limits<std::int64_t>::max() - n
             && observation != 0 && epoch != 0;
    }

    // An index schedules an actual oscillator read inside the unmodified audio loop.
    // This never resamples or interpolates either channel.
    int nextFrame() const noexcept { return valid && used < count ? used * frames / count : -1; }

    void capture (int offset, const std::array<NeedleState, 2>& state) noexcept
    {
        if (offset < 0 || offset != nextFrame()) { valid = false; return; }
        std::array<std::int32_t, 4> resolved {};
        if (! quantize (state, resolved)) { valid = false; return; }
        points[used++] = { offset, resolved[0], resolved[1], resolved[2], resolved[3] };
    }
    void finish (const std::array<NeedleState, 2>& state) noexcept
    {
        valid = valid && used == count && quantize (state, end);
    }

private:
    bool quantize (const std::array<NeedleState, 2>& state,
                   std::array<std::int32_t, 4>& value) noexcept
    {
        for (auto ch = 0; ch < channels; ++ch)
        {
            const auto x = state[static_cast<std::size_t> (ch)];
            if (! std::isfinite (x.value) || ! std::isfinite (x.velocity)
                || std::abs (x.value) > 64.0 || std::abs (x.velocity) > 1000000.0) return false;
            // The physical model can briefly cross below zero. v2 exports the visibly
            // clamped needle position; the model's signed state/velocity remains unchanged.
            value[static_cast<std::size_t> (ch)] = static_cast<std::int32_t> (std::max (0.0, x.value) * 10000.0);
            value[static_cast<std::size_t> (ch + 2)] = static_cast<std::int32_t> (x.velocity * 100.0);
        }
        return true;
    }
};
}

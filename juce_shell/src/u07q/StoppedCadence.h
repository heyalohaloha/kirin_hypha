#pragma once
#include <array>
#include <cstdint>
#include <limits>

namespace hypha::u07q
{
// Readiness for the non-distributable U07Q lane only. These facts do not
// authorize a product measurement, specify the driver, or prove PRE/POST.
struct CadenceWindow
{
    std::uint64_t elapsedNs {}, samples {};
    static constexpr std::uint64_t needed = 8;
    std::uint64_t callbacks {};
    bool prefetch {};

    enum class Verdict { matching, waiting, wrongBuffer, notPaced };
    Verdict compare (std::uint32_t setting, std::uint32_t frames, std::uint32_t rate) const noexcept
    {
        if (! setting || setting != frames) return Verdict::wrongBuffer;
        if (callbacks < needed || ! elapsedNs || ! samples || ! rate) return Verdict::waiting;
        const auto expectedNs = samples * 1000000000ull / rate;
        // Exactly one block size corroborates an operator-provided setting.
        // Allow scheduling jitter, not unrelated burst delivery or a factor-two guess.
        if (elapsedNs < expectedNs * 85 / 100 || elapsedNs > expectedNs * 115 / 100)
            return Verdict::notPaced;
        return Verdict::matching;
    }
};

// Only the native callback writer may mutate this fixed-size, non-allocating state.
// A source/epoch change, seek, scheduling-mode transition or doubtful callback
// requires a fresh continuous window. No synthetic device sample or clock ID.
struct StoppedCadence
{
    CadenceWindow observe (std::uint64_t epoch, std::uint32_t frames, std::uint32_t rate,
                           std::uint64_t sample, std::int64_t stopped,
                           std::uint64_t wall, int mode, std::uint64_t hostTime,
                           bool hasHostTime, bool nativeAndStopped) noexcept
    {
        const bool prefetch = mode == 1;
        const bool usable = nativeAndStopped && epoch && frames && frames <= 4096
            && rate >= 8000 && rate <= 384000 && stopped >= 0
            && (mode == 0 || (prefetch && hasHostTime && hostTime != 0))
            && sample < (std::numeric_limits<std::uint64_t>::max)() - frames && wall;
        if (!usable) { *this = {}; return {}; }
        const auto time = prefetch ? hostTime : wall;
        const bool continuing = epoch == priorEpoch && mode == priorMode && rate == priorRate
            && frames == priorFrames && stopped == priorStopped && sample == nextSample
            && time > lastTime && time - lastTime < 100000000ull
            && wall > lastWall && wall - lastWall < 100000000ull;
        if (! continuing) { callbacks = 0; cursor = 0; }
        times[cursor] = time;
        cursor = (cursor + 1) % times.size();
        if (callbacks < times.size()) ++callbacks;
        const auto oldest = times[(cursor + times.size() - callbacks) % times.size()];
        priorEpoch = epoch; priorMode = mode; priorRate = rate; priorFrames = frames;
        priorStopped = stopped; nextSample = sample + frames; lastTime = time; lastWall = wall;
        return { time - oldest, (callbacks - 1) * frames, callbacks, prefetch };
    }
private:
    std::uint64_t priorEpoch {}, nextSample {}, lastTime {}, lastWall {}, callbacks {}, cursor {};
    std::array<std::uint64_t, CadenceWindow::needed> times {};
    int priorMode {-1};
    std::uint32_t priorRate {}, priorFrames {};
    std::int64_t priorStopped {};
};
}

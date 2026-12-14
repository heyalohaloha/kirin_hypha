#pragma once

#include "AppCompareRefMeasurement.h"
#include "AppCompareRefOutput.h"
#include <chrono>
#include <vector>

namespace hypha::app_compare
{
// Serialized on the product worker, never constructed or run on the audio thread.
// Measure once per explicit Start. No unity fallback and no gain on ordinary A.
class PostAppMatch final
{
public:
    using Clock = std::chrono::steady_clock;
    // Keep legacy owner cases source-compatible. Silence and waiting no longer expire.
    enum class Result { pending, matched, insufficientHeadroom, noSignal, expired, failed };

    explicit PostAppMatch(std::uint64_t generation, Clock::time_point)
        : epoch(generation)
    {
        a.reset(epoch);
        e.reset(epoch);
    }

    ~PostAppMatch() { clearTick(); }

    Result service(RefOutput& route, Clock::time_point)
    {
        auto* queue = route.matchInput(epoch);
        if (! queue) return Result::failed;
        // A DAW request before publication invalidates the entire pending window.
        // Never measure a stale pair across that interruption.
        if (route.mustRestartMatch())
        {
            if (! route.discardInterruptedPairs()) return Result::pending;
            a.reset(epoch);
            e.reset(epoch);
            plan = {};
            ticks = 0;
            clearTick();
            result = Result::pending;
            published = false;
        }
        if (! published && (! route.wantsApp() || route.matchViewHidden())) return Result::pending;
        queue->consume([this, &route](const PostAppMatchQueue::Block& block) {
            if (result != Result::pending) return;
            if ((block.rate != 44100 && block.rate != 48000 && block.rate != 96000)
                || block.channels < 1 || block.channels > 2
                || (rate && (rate != block.rate || channels != block.channels)))
            { clearTick(); result = Result::failed; return; }
            if (! rate)
            {
                rate = block.rate;
                channels = block.channels;
                da.resize(static_cast<std::size_t>(rate / 10 * channels));
                app.resize(da.size());
                weighting.configure(rate);
            }
            const int tick = rate / 10;
            for (int pos = 0; pos < block.frames && result == Result::pending;)
            {
                const auto count = std::min(tick - filled, block.frames - pos);
                std::copy_n(block.a.data() + pos * channels, count * channels, da.data() + filled * channels);
                std::copy_n(block.e.data() + pos * channels, count * channels, app.data() + filled * channels);
                filled += count;
                pos += count;
                if (filled != tick) continue;
                const bool hasA = audible(da.data()), hasE = audible(app.data());
                if (hasA && hasE)
                {
                    // RefMeasurement accepts up to 4096 frames per push.
                    for (int off = 0; off < tick; off += 4096)
                    {
                        const auto n = std::min(4096, tick - off);
                        if (! a.push(da.data() + off * channels, n, rate, channels, epoch)
                            || ! e.push(app.data() + off * channels, n, rate, channels, epoch))
                        { clearTick(); result = Result::failed; return; }
                    }
                    if (ticks < matchWindowTicks) ++ticks;
                }
                clearTick();
                route.noteMatchTick(hasA, hasE, ticks);
                if (! hasA || ! hasE || ticks < matchWindowTicks) continue;
                plan = planMatch(a.facts(), e.facts(), epoch);
                if (admissiblePlan(plan, epoch)) result = Result::matched;
            }
        });
        if (queue->overflow() || ! route.productFrameAccepted(epoch)) return Result::failed;
        if (route.mustRestartMatch() || (! published && route.matchViewHidden())) return Result::pending;
        if (result == Result::matched && ! published)
        {
            route.publishMatch(plan);
            published = true;
        }
        return result;
    }

private:
    const std::uint64_t epoch;
    RefMeasurement a, e;
    MatchPlan plan {};
    // A pair is held on the worker only until the same 100 ms decision.
    // Independent zero-state K filters keep a loud predecessor's tail out
    // of a silent tick. Only accepted, complete pairs feed the REF meters.
    reference_audition::KWeighting weighting;
    std::vector<float> da, app; // allocated once per worker, never on the render thread
    unsigned ticks = 0;
    int rate = 0, channels = 0, filled = 0;
    void clearTick() noexcept
    {
        volatile float* x = da.data();
        volatile float* y = app.data();
        for (int i = 0; i < filled * channels; ++i) { x[i] = 0; y[i] = 0; }
        filled = 0;
    }
    bool audible(const float* pcm) const noexcept
    {
        double sum = 0;
        for (int c = 0; c < channels; ++c)
        {
            reference_audition::KWeighting::State state {};
            for (int i = 0; i < filled; ++i)
            {
                const auto sample = weighting.filter(pcm[i * channels + c], state);
                sum += sample * sample;
            }
        }
        return std::isfinite(sum) && sum > 0 && -0.691 + 10.0 * std::log10(sum / filled) > -70.0;
    }
    Result result = Result::pending;
    bool published = false;
};
}

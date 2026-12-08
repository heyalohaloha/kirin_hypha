#pragma once

#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <vector>

namespace hypha::app_compare
{
struct LatencyPulse
{
    std::uint64_t epoch, clockDomain, sequence, captureFrame;
    std::uint64_t captureNs, handoffNs, callbackNs;
    bool lost;
};

struct LatencyStats
{
    std::uint64_t p50 = 0, p95 = 0, maximum = 0;
};

struct LatencyReport
{
    LatencyStats captureToHandoff, handoffToCallback, captureToCallback;
    std::size_t samples = 0;
    std::uint64_t sequenceGaps = 0, invalidOrLost = 0;
    double captureClockDriftPpm = 0.0;
    bool hasDrift = false;
};

// Worker-only diagnostic; never record PCM, measure wall clocks, or claim audibility.
// Consecutive pulses describe where synthetic markers entered the DAW callback.
class LatencyProbe
{
public:
    LatencyProbe (unsigned rateIn, unsigned channelsIn, std::uint64_t epochIn, std::uint64_t clockIn)
        : rate (rateIn), channels (channelsIn), epoch (epochIn), clock (clockIn) {}

    bool add (const LatencyPulse& p)
    {
        if (rate == 0 || (channels != 1 && channels != 2) || epoch == 0 || clock == 0
            || p.epoch != epoch || p.clockDomain != clock || p.lost
            || p.handoffNs < p.captureNs || p.callbackNs < p.handoffNs
            || (!samples.empty() && (p.sequence <= last.sequence || p.captureFrame <= last.captureFrame
                                     || p.captureNs <= last.captureNs || p.callbackNs < last.callbackNs)))
        {
            if (invalid < std::numeric_limits<std::uint64_t>::max()) ++invalid;
            return false;
        }
        if (samples.size() == 4096)
            return false; // bounded synthetic run; report it before another run
        if (!samples.empty())
        {
            const auto gap = p.sequence - last.sequence - 1;
            gaps += std::min (gap, std::numeric_limits<std::uint64_t>::max() - gaps);
        }
        else first = p;
        last = p;
        samples.push_back (p);
        return true;
    }

    LatencyReport report() const
    {
        LatencyReport r;
        r.samples = samples.size();
        r.sequenceGaps = gaps;
        r.invalidOrLost = invalid;
        if (samples.empty()) return r;
        std::vector<std::uint64_t> a, b, c;
        for (const auto& p : samples)
        {
            a.push_back (p.handoffNs - p.captureNs);
            b.push_back (p.callbackNs - p.handoffNs);
            c.push_back (p.callbackNs - p.captureNs);
        }
        r.captureToHandoff = stats (a);
        r.handoffToCallback = stats (b);
        r.captureToCallback = stats (c);
        if (samples.size() >= 2)
        {
            const auto elapsedNs = static_cast<double> (last.captureNs - first.captureNs);
            const auto nominalNs = static_cast<double> (last.captureFrame - first.captureFrame) * 1.0e9 / rate;
            r.captureClockDriftPpm = (elapsedNs / nominalNs - 1.0) * 1.0e6;
            r.hasDrift = true;
        }
        return r;
    }

private:
    static LatencyStats stats (std::vector<std::uint64_t>& v)
    {
        std::sort (v.begin(), v.end());
        return { v[(v.size() * 50 + 99) / 100 - 1], v[(v.size() * 95 + 99) / 100 - 1], v.back() };
    }
    unsigned rate, channels;
    std::uint64_t epoch, clock, gaps = 0, invalid = 0;
    LatencyPulse first {}, last {};
    std::vector<LatencyPulse> samples;
};
}

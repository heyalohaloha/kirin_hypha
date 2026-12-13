#pragma once
#include <cstdint>
#include <cmath>
#include <optional>
#include <vector>
#include <juce_core/juce_core.h>

// Message-thread snapshot at the worker/UI boundary. Its contents do not grant
// capture authority. Merged with the sig package at the integration boundary.
namespace hypha::measure_face
{
struct PointId
{
    std::uint64_t run {}, ordinal {};
    bool valid() const noexcept { return run != 0 && ordinal != 0; }
    bool operator== (const PointId& p) const noexcept { return run == p.run && ordinal == p.ordinal; }
};
enum class Wave { sine, sweep, twoTone, pink, chirp, step, burst, silence, impulse, multi };
struct Segment
{
    Wave wave { Wave::sine };
    double hz {}, endHz {}, peakDbfs { -18.0 };
    std::uint64_t frames {}, seed {};
    juce::String channel;
};
struct SignalSelection
{
    PointId origin;
    // Exact plan reference plus original segments, not reconstructed from rounded labels.
    std::uint64_t plan {}, calibration {};
    std::uint32_t sampleRate {}, buffer {}, repeats {};
    juce::String host, format, family;
    std::vector<Segment> segments;
    std::size_t focus {};
    bool locked { true }, edited {};
    bool usable() const noexcept
    {
        if (focus >= segments.size() || sampleRate == 0 || repeats == 0 || buffer == 0 || ! plan)
            return false;
        for (const auto& s : segments)
            if (s.frames == 0 || ! std::isfinite (s.hz) || ! std::isfinite (s.endHz)
                || (s.wave != Wave::silence && (! std::isfinite (s.peakDbfs) || s.peakDbfs > 0)))
                return false;
        return true;
    }
};
struct ObservedPoint
{
    SignalSelection selection;
    double delta {}, low {}, high {};
    bool measured {}, coherent {}, refined {}, varying {};
    bool selectable() const noexcept
    {
        return measured && coherent && std::isfinite (delta) && selection.origin.valid()
            && selection.usable() && (! varying || (std::isfinite (low) && std::isfinite (high) && high >= low));
    }
};
struct InventoryEntry
{
    juce::String title, reading, state;
    PointId origin;
    std::vector<float> trend;
};
enum class SessionStage { idle, preparing, measuring, refining, history, complete, stopped, failed };
struct AutoSnapshot
{
    std::uint64_t run {}, revision {};
    SessionStage stage { SessionStage::idle };
    int measured {}, decided {}, extra {};
    juce::String status;
    std::vector<ObservedPoint> points;
    std::vector<InventoryEntry> rows;
    const ObservedPoint* lookup (PointId id) const noexcept
    {
        if (! id.valid() || id.run != run) return nullptr;
        const ObservedPoint* match = nullptr;
        for (const auto& point : points)
            if (point.selection.origin == id)
            {
                if (match || ! point.selectable()) return nullptr;
                match = &point;
            }
        return match;
    }
};
struct SignalSnapshot
{
    SignalSelection selection;
    std::vector<SignalSelection> plans;
    bool viewingPlan { true };
    juce::String status;
};
struct ProductRequest
{
    std::uint64_t generation {}, revision {};
    bool automatic {};
    std::optional<SignalSelection> signal;
};
}

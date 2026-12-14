#pragma once
#include <cstdint>
#include <cmath>
#include <array>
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
    std::array<std::uint8_t, 32> programDigest {};
    std::uint32_t recipeCode {};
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
    std::optional<double> measuredInput;
    std::uint64_t trial {};
    std::vector<std::array<double, 11>> spectrum;
    std::optional<std::array<std::array<double, 5>, 3>> levels;
    std::uint32_t levelFocus {};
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
// Non-RT measured series, immutable at a given run/revision. Missing data is not zero.
enum class Metric { phaseRad, delayMs, impulse, staticDb, envelopeDb, imdDbc, aliasDbc,
                    stereo, loudness, loopback, decay, load, responseDb, harmonicDbc };
struct SampleBin
{
    double x {};
    std::optional<double> pre, post, delta, low, high;
    bool coherent {};
    juce::String missingReason;
};
struct ResultSeries
{
    PointId origin;
    std::uint64_t plan {}, revision {};
    Metric metric {};
    std::vector<SampleBin> bins;
    std::size_t focus {};
    juce::String unit, reference, band;
    std::uint64_t trial {};
    bool qualified {};
    std::optional<double> row; // Folded sweep: measured input frequency (Hz).
    bool matches (const SignalSelection& s) const noexcept
    {
        return qualified && trial && unit.isNotEmpty() && reference.isNotEmpty() && band.isNotEmpty() && s.usable() && ! s.edited && origin.valid() && origin == s.origin
            && plan == s.plan && revision != 0 && focus < bins.size();
    }
};
struct SignalSnapshot
{
    SignalSelection selection;
    std::vector<SignalSelection> plans;
    bool viewingPlan { true };
    juce::String status;
    std::vector<ResultSeries> results;
};
struct ProductRequest
{
    std::uint64_t generation {}, revision {};
    bool automatic {};
    std::optional<SignalSelection> signal;
};
}

// The message thread owns these snapshots. Neither a copied identifier nor
// editable display data can arm a PRE callback. Only POST can issue a lease.
namespace hypha::signal_product
{
using Word = std::uint64_t;
struct HostEvidence
{
    char os[128] {}, arch[32] {}, executable[128] {}, version[128] {};
    Word prepare {}, clockEpoch {}, deviceIdentity {};
    std::uint32_t rate {}, buffer {}, frames {};
    std::uint8_t wrapper {}, channels {}, precision {}, clockSource {};
};
struct EndpointIdentity
{
    HostEvidence host {};
    char build[128] {}, project[65] {}, instance[65] {};
    std::uint32_t process {};
    std::uint8_t post {}, route {};
    Word topology {};
};
struct PairKey
{
    EndpointIdentity pre {}, post {};
    Word generation {}, clock {}, plan {}, run {}, take {};
};
struct PreparedRun { PairKey pair {}; Word preparation {}; };
struct ArmedRun { PreparedRun prepared {}; Word publication {}; };
struct RunPermit { ArmedRun armed {}; Word press {}, revision {}, remaining {}; };
struct RecipeTicket { Word plan {}, ordinal {}; measure_face::SignalSelection selection; };
struct CapturedTake { RecipeTicket recipe; PairKey pair; Word offset {}, frames {}; };
using PointId = measure_face::PointId;
using SignalSelection = measure_face::SignalSelection;
using ObservedMetric = measure_face::ObservedPoint;
struct AutoSession { Word run {}; std::vector<RecipeTicket> recipes; };
// Private to this POST and this run. No measure_face or FFI layout change.
struct FloorUse { PointId origin; Word trial; };
struct ResultSnapshot
{
    measure_face::AutoSnapshot automatic;
    measure_face::SignalSnapshot signal;
    std::vector<FloorUse> upperBounds;
};
}

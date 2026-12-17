#pragma once
#include <algorithm>
#include <array>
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
    std::array<std::uint8_t, 32> programDigest {};
    std::uint32_t recipeCode {};
    bool passive() const noexcept
    {
        return recipeCode == 10 || recipeCode == 30 || recipeCode == 44
            || family == "SYNC" || family == "THD+N" || family == "CPU";
    }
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
    bool displayOnlySummary() const
    {
        if (origin.valid() || ! reading.endsWith (" dB")) return false;
        // Accepted history/THD summaries are evidence, not replayable points.
        if (title == "DISTORTION") return state.startsWith ("THD ") && reading.contains (" ... ");
        return (title == "AMPLITUDE" || title == "DYNAMICS")
            && (state == "STABLE" || state == "HISTORY" || state == "VARYING");
    }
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
    std::uint64_t fileToken {}; // POST presentation only; never grants a measurement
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
    // Physical row coordinate: FOLD input Hz or DECAY band centre Hz. Absence is not zero.
    std::optional<double> row;
    std::uint64_t loopCalibration {};
    bool supportsPlot() const noexcept
    {
        return (metric == Metric::responseDb && unit == "dB")
            || (metric == Metric::phaseRad && unit == "rad")
            || (metric == Metric::delayMs && unit == "ms")
            || (metric == Metric::impulse && unit == "FS")
            || (metric == Metric::harmonicDbc && (
                   (unit == "dBc" && ((band == "SWEEP" && (reference == "H2" || reference == "H3" || reference == "H4" || reference == "H5"))
                       || (band == "HARMONICS" && reference == "POST / FUNDAMENTAL")))
                || (unit == "dB" && band == "LEVEL x FREQ" && reference == "THD")))
            || (metric == Metric::load && unit == "ms" && band == "CHAIN" && (reference == "P50" || reference == "P99"))
            || (metric == Metric::decay && unit == "dB")
            || (metric == Metric::loopback && unit == "samples")
            || (metric == Metric::loudness
                && ((unit == "LUFS" && reference == "INTEGRATED")
                 || (unit == "dBTP" && reference == "TRUE PEAK")
                 || (unit == "dBFS" && reference == "SAMPLE PEAK")
                 || (unit == "dB" && reference == "INTERSAMPLE")))
            || (metric == Metric::stereo && (unit == "dB" || (unit == "rad" && reference.endsWith (" PHASE"))))
            || (metric == Metric::aliasDbc && unit == "dBc")
            || (metric == Metric::imdDbc && unit == "dBc")
            || ((metric == Metric::staticDb || metric == Metric::envelopeDb) && unit == "dBFS");
    }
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
    // Worker supplies a separately pinned, verified chain. Never infer one from a neighbour.
    std::optional<SignalSelection> phaseComparison;
    // UI-only response cursor; the immutable worker data never supplies a page.
    struct ResponseView { std::size_t page {}; } response;
    std::size_t responsePages (std::size_t* selected = nullptr) const noexcept
    {
        if (phaseComparison || results.size() < 2) return 0;
        const auto& first = results.front();
        if (first.metric == Metric::stereo)
        {
            if (first.band != "L/R" && first.band != "M/S") return 0;
            const bool ms = first.band == "M/S";
            bool extra = false;
            for (const auto& r : results)
            {
                if (! r.matches (selection) || r.trial != first.trial || r.revision != first.revision
                    || r.metric != first.metric || r.band != first.band || ! r.supportsPlot()) return 0;
                if (r.reference == (ms ? "M-S GAIN" : "L-R GAIN") || r.reference == (ms ? "M-S PHASE" : "L-R PHASE")
                    || r.reference == (ms ? "M>S XT" : "L>R XT") || r.reference == (ms ? "S>M XT" : "R>L XT")) extra = true;
            }
            return extra ? 2 : 0;
        }
        std::size_t count = 0;
        bool full = false, inBands = false;
        for (std::size_t i = 0; i < results.size(); ++i)
        {
            const auto& r = results[i];
            if (! r.matches (selection) || r.trial != results.front().trial || r.revision != results.front().revision) return 0;
            if (r.metric == Metric::decay)
            {
                if (! r.supportsPlot()) return 0;
                if (! r.row)
                {
                    if (full || inBands) return 0;
                    full = true;
                }
                else
                {
                    if (inBands) continue;
                    inBands = true;
                }
            }
            else if (full || inBands || (r.metric != Metric::phaseRad && r.metric != Metric::delayMs
                                 && r.metric != Metric::impulse && r.metric != Metric::responseDb
                                 && ! (r.metric == Metric::harmonicDbc && r.band == "LEVEL x FREQ"
                                       && results.front().band == r.band && r.supportsPlot())))
                return 0;
            if (! r.supportsPlot()) continue;
            if (selected && count == response.page) *selected = i;
            ++count;
        }
        return count;
    }
    bool hasPages() const noexcept
    {
        const auto total = responsePages();
        return total > 1 && response.page < total;
    }
    std::size_t resultIndex() const noexcept
    {
        std::size_t index {};
        return response.page < responsePages (&index) ? index : 0;
    }
    bool hasPhasePair() const noexcept
    {
        if (! phaseComparison || results.size() != 2) return false;
        const auto& a = results[0];
        const auto& b = results[1];
        return a.matches (selection) && b.matches (*phaseComparison)
            && a.metric == Metric::phaseRad && b.metric == a.metric && a.unit == "rad" && b.unit == a.unit
            && a.band == b.band && a.reference == b.reference
            && (! (a.origin == b.origin) || a.trial != b.trial)
            && selection.locked && phaseComparison->locked
            && selection.sampleRate == phaseComparison->sampleRate
            && selection.calibration == phaseComparison->calibration
            && selection.buffer == phaseComparison->buffer && selection.repeats == phaseComparison->repeats
            && selection.family == phaseComparison->family && selection.segments.size() == phaseComparison->segments.size()
            && std::equal (selection.segments.begin(), selection.segments.end(), phaseComparison->segments.begin(),
                [] (const auto& x, const auto& y) {
                    return x.wave == y.wave && x.hz == y.hz && x.endHz == y.endHz && x.frames == y.frames
                        && x.seed == y.seed && x.channel == y.channel && x.peakDbfs == y.peakDbfs;
                });
    }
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

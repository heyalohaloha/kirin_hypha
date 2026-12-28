#pragma once
#include "ProductWaitCause.h"
#include <algorithm>
#include <array>
#include <cstddef>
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
    std::uint8_t measuredChannels {}; // Accepted native host geometry; 0 is unknown.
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
    std::vector<std::array<double, 11>> added; // the sweep's added frequencies; not among the rows above
    std::optional<std::array<std::array<double, 5>, 3>> levels;
    std::uint32_t levelFocus {};
    // Why a level point is not one number (ProductTemporalReasons), or 0.
    std::uint32_t reason {};
    bool postClipWarning {}; // transient raw sample evidence, never serialized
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
    juce::String measuredChannel; // Explicit non-selectable reading provenance only.
    bool displayOnlySummary() const
    {
        if (origin.valid() || ! reading.endsWith (" dB")) return false;
        // The last 100 ms is a display-only observation, never a measured point.
        if (title == "DYNAMICS" && (state == "STILL MOVING" || state == "GAIN UNCHANGED")) return true;
        // Accepted history/THD summaries are evidence, not replayable points.
        if (title == "DISTORTION") return state.startsWith ("THD ") && (reading.contains (" ... ") || reading.startsWith ("<= "));
        return (title == "AMPLITUDE" || title == "DYNAMICS")
            && (state == "STABLE" || state == "HISTORY" || state == "VARYING");
    }
    bool presentsReading (bool haveSelectablePoint) const
    {
        return reading.isNotEmpty() && (haveSelectablePoint || displayOnlySummary());
    }
};
enum class SessionStage { idle, preparing, measuring, refining, history, complete, stopped, failed };
struct AutoSnapshot
{
    std::uint64_t run {}, revision {};
    SessionStage stage { SessionStage::idle };
    int measured {}, decided {}, extra {};
    int unfound {}; // of the PARTIAL count: nothing there to measure
    std::uint32_t lastOrdinal {}; // an ordinal at or below it means the list went back
    bool loadUnread {}; // the processing time was counted, but cannot be shown
    double plannedLeftMs {}; // items not finished yet, before the observed pace corrects it
    juce::String status;
    juce::StringArray pair; // POST, PRE, PRE id, project, connection generation when accepted
    std::vector<ObservedPoint> points;
    std::vector<InventoryEntry> rows;
    std::uint64_t fileToken {}; // POST presentation only; never grants a measurement
    bool resumable {}, continuing {}; // a stopped list can continue; the next press will
    bool resumeOnRelease {}; // stopped, POST still held: it can continue once the output is back
    bool signalOwnedStage {}; // set by the accepted native request, not the selected tab
    bool hiddenForeignResult {}; // view copy only: no previous result for current AUTO face
    bool hiddenForeignBusy {}; // retain the previous mode’s busy interlock, not its visible stage
    std::uint64_t autoObservedRun {}, interruptedRun {}; // Non-wire provenance from accepted native AUTO rows.
    // Why the latest AUTO press stopped (signal_product::wait_cause::Cause, 0 unknown).
    bool ended {};
    std::uint8_t endCause {}, endChannels {}; // channels: see wait_cause::Book::note
    // Stopped part-way, and not by the user's own Stop: the screen says why.
    // The next press replaces the last reason on screen.
    // The reason on screen before the latest press, until that press shows something of its own.
    struct EarlierEnd { std::uint64_t run {}; int measured {}; std::uint8_t cause {}, channels {}; } earlier;
    bool checkRefused {}; // that press ended with no reason of its own and no new item
    void forgetEnd() noexcept // the next press
    {
        if (ended && endCause && endCause != static_cast<std::uint8_t> (signal_product::wait_cause::Cause::userStop))
            earlier = { run, measured, endCause, endChannels };
        ended = checkRefused = false; endCause = endChannels = 0;
    }
    // A stopped list keeps the reason it stopped for when only the check press after it failed.
    void noteEnd (std::uint8_t cause, std::uint8_t channels) noexcept
    {
        checkRefused = ! cause && earlier.cause && earlier.run == run && earlier.measured == measured;
        ended = true;
        endCause = checkRefused ? earlier.cause : cause;
        endChannels = checkRefused ? earlier.channels : channels;
    }
    bool endedOnItsOwn() const noexcept { return ended && endCause != static_cast<std::uint8_t> (signal_product::wait_cause::Cause::userStop) && stage != SessionStage::complete; }
    bool knowsAutoInterruption (bool explicitStop, std::uint64_t revokedGeneration,
                               bool authoritativePathChange, std::uint64_t idleReplacement) const noexcept
    {
        // A failed registry/status lookup gives no observation about this run.
        // A current stopped offer replacing our run requires a nonzero witness.
        return run != 0 && measured > 0 && autoObservedRun == run && stage != SessionStage::complete
            && (explicitStop || revokedGeneration == run || authoritativePathChange
                || (idleReplacement != 0 && idleReplacement != run));
    }
    bool hasInterruptedResults() const noexcept
    {
        // The next offer returns the stage to idle; the partial list stays partial.
        return (stage == SessionStage::stopped || stage == SessionStage::idle) && measured > 0 && run != 0
            && autoObservedRun == run && interruptedRun == run;
    }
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
    std::optional<std::array<double, 2>> compressorEstimate; // ratio, threshold; accepted same-run Static only
    PointId dynamicsGainUnchanged {}; // accepted same-run kind49, presentation evidence only
    bool compressorEstimateReference {}; // at least one nearly settled static point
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
    bool added {}; // a sweep frequency beside the 31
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
    // Load only: the blocks the measuring side counted over the whole take (sync marker included).
    unsigned blocks {};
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
    juce::StringArray pair; // as AutoSnapshot::pair, of the standalone reading
    std::vector<ResultSeries> results;
    // Worker supplies a separately pinned, verified chain. Never infer one from a neighbour.
    std::optional<SignalSelection> phaseComparison;
    // UI-only response cursor; the immutable worker data never supplies a page.
    struct ResponseView { std::size_t page {}; } response;
    bool takeRequested {}, takeInterrupted {}; // Native acceptance, then a separately observed stop.
    std::uint64_t takeGeneration {}, takePilotGeneration {}, takeStopGeneration {};
    // The receipt of the current plan's saved-ready reading; a new plan, take,
    // pair or format clears it. The plan face offers Save even beside a series.
    std::uint64_t standaloneReceipt {};
    // That receipt's numbers as it arrived. `status` moves on to guidance; this stays.
    juce::String receiptWords;
    // PRE and POST LUFS-M of that same receipt, for a LEVEL plan only.
    std::optional<std::array<double, 2>> loudness;
    // Why the latest SIGNAL take stopped on its own (wait_cause::Cause, 0 none), and its press.
    std::uint8_t endCause {}, endChannels {};
    std::uint64_t takeAction {};
    bool fileResultVisible() const noexcept
    {
        return ! selection.usable() || ! viewingPlan
            || (standaloneReceipt != 0 && ! takeRequested && ! takeInterrupted);
    }
    bool acceptsStopGeneration (std::uint64_t generation) const noexcept
    {
        return takeRequested && generation != 0
            // Pilot 3 has its own Stop ID before the second press.
            && (generation == takeGeneration || generation == takePilotGeneration || generation == takeAction);
    }
    bool observeTakeInterruption (std::uint64_t revokedGeneration) noexcept
    {
        if (takeInterrupted || (! acceptsStopGeneration (takeStopGeneration)
            && ! acceptsStopGeneration (revokedGeneration))) return false;
        takeRequested = false;
        takeInterrupted = true;
        return true;
    }
    void startTake (std::uint64_t generation, bool continuingPilot) noexcept
    {
        // The second press has its own token. Stop may still address
        // the preceding pilot action. Never carry an unrelated previous take.
        if (! continuingPilot || ! takeRequested) takePilotGeneration = generation;
        standaloneReceipt = 0, receiptWords.clear();
        loudness.reset(); pair.clear(); // the next measurement's data; "View results" already holds its copy
        takeGeneration = generation;
        takeStopGeneration = 0;
        takeRequested = generation != 0;
        takeInterrupted = false;
        endCause = endChannels = 0; takeAction = 0;
    }
    void resetForFormat() noexcept
    {
        const bool interrupted = takeRequested || (takeInterrupted && endCause != 0);
        const auto cause = endCause;
        const auto channels = endChannels;
        startTake (0, false);
        if (! interrupted) return;
        takeInterrupted = true;
        endCause = cause ? cause : static_cast<std::uint8_t> (signal_product::wait_cause::Cause::formatChange);
        endChannels = channels;
    }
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
        std::size_t count = 0, lead = 0;
        std::array<std::size_t, 16> pages {};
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
            if (count < pages.size()) pages[count] = i;
            if (selection.recipeCode == 23 && r.metric == Metric::responseDb) lead = count;
            ++count;
        }
        // Display order only: a sweep opens on its frequency response.
        const auto page = response.page;
        if (selected && page < std::min (count, pages.size()))
            *selected = pages[page == 0 ? lead : page <= lead ? page - 1 : page];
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
    std::uint64_t logicPress {}; // local diagnostics only; not a control grant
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
static_assert (sizeof (HostEvidence) == 456);
static_assert (alignof (HostEvidence) == 8 && offsetof (HostEvidence, os) == 0
               && offsetof (HostEvidence, arch) == 128 && offsetof (HostEvidence, executable) == 160
               && offsetof (HostEvidence, version) == 288 && offsetof (HostEvidence, prepare) == 416
               && offsetof (HostEvidence, clockEpoch) == 424 && offsetof (HostEvidence, deviceIdentity) == 432
               && offsetof (HostEvidence, rate) == 440 && offsetof (HostEvidence, buffer) == 444
               && offsetof (HostEvidence, frames) == 448 && offsetof (HostEvidence, wrapper) == 452
               && offsetof (HostEvidence, channels) == 453 && offsetof (HostEvidence, precision) == 454
               && offsetof (HostEvidence, clockSource) == 455);
struct EndpointIdentity
{
    HostEvidence host {};
    char build[128] {}, project[65] {}, instance[65] {};
    std::uint32_t process {};
    std::uint8_t post {}, route {};
    std::uint8_t wired {}; // POST only: 1 when nothing but this track carries the chosen PRE's sound out
    Word topology {};
};
static_assert (offsetof (EndpointIdentity, wired) == 722 && offsetof (EndpointIdentity, topology) == 728
               && sizeof (EndpointIdentity) == 736);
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

    // The editor owns its read cursor. Reopening must also recover a standalone
    // SIGNAL receipt or a blocked start that has no AUTO file token.
    bool copyForView (measure_face::AutoSnapshot& a, measure_face::SignalSnapshot& s) const
    {
        if (a.revision == automatic.revision) return false;
        a = automatic;
        s = signal;
        return true;
    }
};

// Project only the message-thread view. The worker's accepted result, receipt,
// and safety state remain untouched, so a SIGNAL Save is not destroyed by tabs.
inline void scopeResultView (unsigned mode, bool currentAuto, measure_face::AutoSnapshot& a,
                             measure_face::SignalSnapshot& signal)
{
    using Stage = measure_face::SessionStage;
    const bool busy = a.stage == Stage::measuring || a.stage == Stage::refining
        || a.stage == Stage::history || (a.stage == Stage::preparing
            && ! (a.status == "PRESS" || a.status.startsWith ("PRESS ")));
    if (mode == 0u && a.signalOwnedStage && ! currentAuto)
    {
        const auto revision = a.revision;
        a = {};
        a.revision = revision;
        a.hiddenForeignResult = true;
        a.hiddenForeignBusy = busy;
        signal.status.clear(); // the current native control supplies the next-start reason
    }
    else if (mode == 1u)
    {
        const auto revision = a.revision;
        a = {};
        a.revision = revision;
        a.hiddenForeignBusy = busy;
    }
    else if (mode == 2u && currentAuto && signal.takeGeneration == 0
             // A plan opened from a row of this list is part of it: the list stays as it was.
             && ! (signal.selection.origin.valid() && signal.selection.origin.run == a.run))
    {
        // An explicit AUTO-origin selection is still available to inspect; it
        // does not mean a standalone SIGNAL has reached the same stage.
        a.hiddenForeignBusy = busy;
        a.stage = measure_face::SessionStage::idle;
        a.status.clear();
        a.measured = a.decided = a.extra = 0;
        a.fileToken = 0;
        if (! signal.status.startsWith ("PRESS") && ! signal.status.startsWith ("BLOCKED "))
            signal.status.clear();
    }
}
}

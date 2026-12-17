#pragma once
#include "ProductSignalApi.h"
#include "ProductMeasurementSeries.h"
#include <algorithm>

namespace hypha::signal_product
{
inline bool validLoad (const hypha::measure_face::ObservedPoint& p)
{
    if (! p.trial || ! p.levels || ! p.measured || ! p.selection.usable() || p.selection.edited
        || ! p.selection.locked || p.selection.repeats != 3 || p.selection.segments.size() != 1
        || p.selection.segments.front().wave != hypha::measure_face::Wave::pink) return false;
    const auto& time = p.levels->front();
    return std::isfinite (time[0]) && time[0] > 0. && std::isfinite (time[1]) && time[1] >= time[0]
        && time[2] == 200. && time[3] == p.selection.buffer && time[4] == p.selection.sampleRate;
}

// This is the same third Pink take, not a second play or a second audio capture.
// CPU observes host intervals, not the coherence of the transfer estimate.
inline bool acceptLoad (measure_face::AutoSnapshot& out, std::uint32_t ordinal)
{
    using namespace measure_face;
    const ObservedPoint* pink = nullptr;
    for (const auto& entry : out.points)
    {
        const auto& origin = entry.selection.origin;
        if (origin.ordinal == ordinal || origin.run != out.run || entry.selection.recipeCode == 44) return false;
        if (entry.selection.recipeCode != 13) continue;
        if (pink || ! origin.valid() || origin.ordinal >= ordinal || ! validLoad (entry)) return false;
        pink = &entry;
    }
    if (! pink) return false;
    ObservedPoint cpu;
    cpu.selection = pink->selection;
    cpu.selection.origin.ordinal = ordinal;
    cpu.selection.family = "CPU";
    cpu.selection.recipeCode = 44;
    cpu.levels = pink->levels;
    cpu.trial = pink->trial;
    cpu.measured = cpu.coherent = true;
    cpu.delta = cpu.low = cpu.levels->front()[0];
    cpu.high = cpu.levels->front()[1];
    out.points.push_back (std::move (cpu));
    return true;
}

inline void exposeLoad (const measure_face::AutoSnapshot& out, measure_face::SignalSnapshot& signal,
                        const measure_face::ObservedPoint& p)
{
    using namespace measure_face;
    if (out.stage != SessionStage::complete || ! validLoad (p) || p.selection.recipeCode != 44) return;
    for (int i = 0; i < 2; ++i)
    {
        ResultSeries line;
        line.origin = p.selection.origin;
        line.plan = p.selection.plan;
        line.revision = out.revision;
        line.metric = Metric::load;
        line.unit = "ms"; line.reference = i == 0 ? "P50" : "P99"; line.band = "CHAIN";
        line.trial = p.trial;
        line.qualified = true;
        SampleBin block;
        block.x = p.selection.buffer;
        block.post = p.levels->front()[static_cast<size_t> (i)];
        block.coherent = true;
        line.bins.push_back (std::move (block));
        signal.results.push_back (std::move (line));
    }
}

inline juce::String dynamicsLabel (const NativeResult& p)
{
    const auto value = [&] (int n) {
        if ((p.qualifier & (1u << n)) != 0)
            return juce::String (p.levels[0][n], 2) + "..." + juce::String (p.levels[2][n], 2);
        return juce::String (p.levels[1][n], 2);
    };
    return "63% / 10-90%  A " + value (0) + "/" + value (1) + " R " + value (2) + "/" + value (3) + " ms";
}
inline juce::String distortionLabel (const NativeResult& p)
{
    const auto& t = p.levels[0];
    if (! std::isfinite (t[2]) || t[2] <= 0. || t[2] > 20000.) return {};
    auto text = juce::String ("THD ");
    switch (p.qualifier)
    {
        case 1: text << juce::String (t[0], 2) << " dB"; break;
        case 2: text << juce::String (t[0], 2) << " ... " << juce::String (t[1], 2) << " dB"; break;
        case 3: text << "BELOW FLOOR"; break;
        case 4: text << "OUT OF RANGE"; break;
        default: text << juce::String::fromUTF8 (u8"—"); break;
    }
    text << " / " << juce::String (t[2] / 1000., 2) << " kHz";
    return text;
}
// No result data crosses the realtime callback. The native registry hands
// the owner of this POST an immutable, consumed point from its exact run.
inline bool appendAuto (hypha::measure_face::AutoSnapshot& out, const hypha::signal_product::NativeResult& p,
                 const hypha::signal_product::HostEvidence& host, std::vector<FloorUse>& upperBounds)
{
    using namespace hypha::measure_face;
    if (! p.session || ! p.ordinal || ! p.plan || ! p.receipt || ! p.frames || ! p.count
        || ! p.measured || p.measured > p.total || p.total > 16384 || p.missing > p.total - p.measured
        || ! std::isfinite (p.peak) || p.peak > 0 || ! std::isfinite (p.hz) || ! std::isfinite (p.value)
        || ! std::isfinite (p.low) || ! std::isfinite (p.high) || p.low > p.high || p.finished > 1
        || (p.finished && p.missing != p.total - p.measured)
        || std::none_of (p.digest.begin(), p.digest.end(), [] (auto v) { return v != 0; })) return false;
    const bool waiting = p.kind >= 37 && p.kind <= 39;
    const bool limitedFloor = (p.gaps & 32u) != 0;
    if (limitedFloor && p.kind != 23 && p.kind != 25 && ! matrix_read::axis (p.kind)) return false;
    const auto loadOrdinal = p.gaps >> 9; const auto reason = (p.gaps >> 6) & 7u;
    if (reason > 5u || (reason != 0) != ((p.gaps & 2u) != 0)
        || (loadOrdinal && (reason || loadOrdinal <= p.ordinal || loadOrdinal > p.total))
        || (! waiting && p.projectionCount)) return false;
    const bool missingGainTakes = (p.kind == 11 || p.kind == 12) && p.levels[2][3] == 1.
        && p.levels[2][4] >= 2. && p.levels[2][4] <= 4.;
    const bool unsupported = missingGainTakes || waiting || p.kind == 18 || p.kind == 20 || p.kind == 22 || p.kind == 24 || p.kind == 31 || p.kind == 36;
    const auto previous = static_cast<std::uint32_t> (out.measured) + (loadOrdinal ? 1u : 0u);
    if (out.measured && (out.run != p.session || (unsupported ? p.measured != previous : p.measured <= previous))) return false;
    if (! out.measured)
    {
        upperBounds.clear();
        out.run = p.session;
        out.rows.clear();
        for (const auto* title : { "DELAY", "AMPLITUDE", "DYNAMICS", "DISTORTION", "STEREO", "LOUDNESS" })
            out.rows.push_back ({ title, {}, juce::String::fromUTF8 (u8"—"), {}, {} });
    }
    if (out.rows.size() != 6) return false;
    SignalSelection selected;
    selected.origin = { p.session, p.ordinal };
    selected.host = juce::String::fromUTF8 (host.executable);
    selected.format = host.wrapper == 1 ? "AU" : (host.wrapper == 2 ? "VST3" : "AAX");
    selected.sampleRate = host.rate;
    selected.buffer = host.buffer;
    selected.plan = p.plan;
    selected.locked = true;
    selected.repeats = p.count;
    selected.recipeCode = p.kind;
    selected.programDigest = p.digest;
    std::size_t row = 0;
    juce::String unit, channel = "L/R";
    auto wave = Wave::sine;
    switch (p.kind)
    {
        case 40: case 41: case 42:
            selected.family = p.kind == 42 ? "FOLD" : (p.kind == 40 ? "SMPTE" : "TWIN");
            wave = p.kind == 42 ? Wave::sweep : Wave::twoTone;
            row = 3; unit = " dBc";
            break;
        case 37: case 38: case 39:
        {
            const auto bit = 4u << (p.kind-37);
            if (p.count != 3 || ! p.missing || !(bit & p.gaps) || p.projectionCount || p.qualifier) return false;
            // No reproducible excess: do not present an obsolete result.
            out.rows[3].origin = {};
            out.rows[3].reading.clear();
            out.rows[3].trend.clear();
            out.rows[3].state = "BELOW PRE OR VARYING";
            break;
        }
        case 24:
        {
            if (p.count != 3 || ! p.missing) return false;
            auto& entry = out.rows[p.qualifier == 1 ? 3 : 1];
            entry.origin = {}; entry.reading.clear(); entry.trend.clear();
            entry.state = "NO INDEPENDENT FLOOR";
            break;
        }
        case 32: case 33: case 34: case 35:
            if (p.frames != 131072 || p.peak != -18. || p.count != 3 || ! p.qualifier || p.qualifier > 31) return false;
            channel = p.kind == 32 ? "L" : p.kind == 33 ? "R" : p.kind == 34 ? "M" : "S";
            selected.family = "STEREO"; wave = Wave::sweep; row = 4; break;
        case 36:
            if (p.count != 3 || ! p.missing) return false;
            out.rows[4].origin = {};
            out.rows[4].reading.clear(); out.rows[4].trend.clear();
            out.rows[4].state = "NO QUALIFIED AXIS";
            break;
        case 25: selected.family = "HARMONIC SWEEP"; wave = Wave::sweep; row = 3; break;
        case 23: selected.family = "SWEEP"; wave = Wave::sweep; row = 1; break;
        case 10: selected.family = "SYNC"; wave = Wave::chirp; unit = " samples"; break;
        case 11: selected.family = "LEVEL x FREQ"; row = 1; unit = " dB"; break;
        case 12: selected.family = "STATIC"; row = 2; unit = " dB"; break;
        case 13: selected.family = "PINK"; wave = Wave::pink; row = 1; break;
        case 14: selected.family = "TRUE PEAK"; channel = "L"; row = 5; unit = " dB"; break;
        case 15: // Never flatten two different conditioning paths into one editable segment.
        {
            if (p.count != 6 || p.qualifier > 12 || (p.qualifier & 3u) == 3u
                || ((p.qualifier & 8u) && (p.qualifier & 3u))) return false;
            auto& entry = out.rows[(p.qualifier & 4u) ? 2 : 1];
            entry.origin = {}; entry.trend.clear();
            if (p.qualifier & 8u) { entry.state = "UNSETTLED"; entry.reading.clear(); break; }
            const bool spread = (p.qualifier & 2u) != 0;
            entry.state = spread ? "VARYING" : ((p.qualifier & 1u) ? "HISTORY" : "STABLE");
            entry.reading = (spread ? (juce::String (p.low, 2) + " ... " + juce::String (p.high, 2))
                                    : juce::String (p.value, 2)) + " dB";
            break;
        }
        case 16: selected.family = "LOUDNESS"; wave = Wave::pink; row = 5; unit = " LU"; break;
        case 27: case 28: selected.family = "HARMONICS"; row = 3; break;
        case 30: // The scalar and independent floor share this same immutable receipt.
            if (p.count == 3 && p.qualifier == 1 && p.frames == 65536 && p.peak == -18.
                && std::isfinite (p.measuredInput) && p.hz > 0. && p.hz < host.rate*0.5
                && p.hz == std::round (1000. * p.frames / host.rate) * host.rate / p.frames
                && p.levels[0][2] == std::min (20000., host.rate*0.5) && p.low <= p.value && p.value <= p.high && p.high-p.low <= 0.05)
            { selected.family = "THD+N"; row = 3; break; }
            [[fallthrough]];
        case 29: case 31:
            if (p.count != 3 || (p.kind == 31 && ! p.missing)) return false;
            out.rows[3].origin = {};
            out.rows[3].reading = p.kind == 30 ? juce::String() : hypha::signal_product::toneLabel (p);
            out.rows[3].state = p.kind == 31 ? "PARTIAL" : (p.kind == 30 && p.qualifier == 2 ? "VARYING" : "");
            break;
        case 26: selected.family = "BURST"; wave = Wave::burst; row = 2; unit = " %"; break;
        case 19: selected.family = "STEP"; wave = Wave::step; row = 2; unit = " %"; break;
        case 21: selected.family = "ATTACK RELEASE"; wave = Wave::step; row = 2; unit = " ms"; break;
        case 22:
            if (p.count != 3 || ! p.missing) return false;
            out.rows[2].origin = {};
            out.rows[2].reading.clear();
            out.rows[2].state = "NO RESOLVED TRANSITION";
            break;
        case 20:
            if (p.count != 3 || ! p.missing) return false;
            out.rows[2].origin = {};
            out.rows[2].reading.clear();
            out.rows[2].state = p.qualifier ? "NO STABLE BURST" : "NO STABLE STEP";
            break;
        case 18:
        {
            if (p.count != 3 || ! p.missing || p.qualifier > 1 || ! std::isfinite (p.measuredInput)) return false;
            auto& entry = out.rows[2];
            entry.origin = {};
            entry.state = p.qualifier ? "UNSETTLED" : "NO QUIET REFERENCE";
            entry.reading = p.qualifier ? juce::String (p.low, 2) + " ... " + juce::String (p.high, 2) + " dBFS RMS" : juce::String();
            ObservedPoint missing;
            missing.selection = selected;
            missing.trial = p.receipt;
            missing.measuredInput = p.measuredInput;
            missing.varying = p.qualifier != 0;
            out.points.push_back (std::move (missing));
            break;
        }
        case 17: selected.family = "TRUE PEAK PAIR"; wave = Wave::twoTone; row = 5; unit = " dB"; break;
        default: return false;
    }
    if (missingGainTakes)
    {
        auto& entry = out.rows[row];
        entry.origin = {}; entry.reading.clear();
        entry.state = p.levels[2][4] == 3. ? "BELOW FLOOR" : p.levels[2][4] == 4. ? "OUT OF RANGE" : "NOT MEASURED";
    }
    if (! unsupported && p.kind != 15 && p.kind != 29 && (p.kind != 30 || selected.family == "THD+N"))
    {
        selected.segments.push_back ({ wave, p.hz, 0., p.peak, p.frames, p.seed, channel });
        if (! selected.usable() || out.lookup (selected.origin) != nullptr) return false;
        const bool grid = p.kind == 11 || p.kind == 12;
        const auto gainState = p.levels[2][4]; // core Repeatability, not THD
        if (grid && gainState != 0. && gainState != 1. && gainState != 2. && gainState != 3. && gainState != 4.) return false;
        const bool missingGain = grid && gainState >= 2.;
        const bool varying = grid ? gainState == 1. : p.kind == 21 ? p.qualifier != 0
            : (p.kind == 27 || p.kind == 28 || p.kind == 30) ? p.qualifier == 2
            : p.kind != 10 && p.kind != 23 && p.high - p.low > 0.100000000001;
        // True peak is retained in its own observation and saved result, never on the LU card.
        InventoryEntry nonLoudness; auto& entry = (p.kind == 14 || p.kind == 17) ? nonLoudness : out.rows[row];
        // SYNC is a read-only measured loopback view, never a replay.
        const bool showDelay = p.kind == 10 && (p.gaps & 1u) != 0;
        if (p.kind != 10 || showDelay) entry.origin = selected.origin;
        entry.state = varying ? "VARYING" : "";
        entry.reading = (varying ? (juce::String (p.low, 2) + " ... " + juce::String (p.high, 2))
                                  : juce::String (p.value, 2)) + unit;
        if (missingGain)
        {
            entry.origin = {}; entry.reading.clear();
            entry.state = gainState == 3. ? "BELOW FLOOR" : gainState == 4. ? "OUT OF RANGE" : "NOT MEASURED";
        }
        if (p.kind >= 40 && p.kind <= 42) entry.reading = measured::residualLabel (p);
        if (p.kind == 27 || p.kind == 28)
        {
            entry.reading = hypha::signal_product::toneLabel (p);
            if (p.qualifier != 1 && p.qualifier != 2) entry.origin = {};
            entry.state = p.qualifier == 2 ? "VARYING" : "";
        }
        if (p.kind == 25)
        {
            entry.reading = hypha::signal_product::spectral::order (p);
            if (! p.qualifier) { entry.state = "PARTIAL"; entry.origin = {}; }
        }
        if (p.kind == 23)
        {
            if (p.count != 3 || p.low < 0 || p.value < p.low || p.value > p.high || p.high < 1) return false;
            entry.reading = "SWEEP " + juce::String (static_cast<int> (p.value)) + "/" + juce::String (static_cast<int> (p.high));
            entry.state = "CHECKING";
            entry.origin = {};
        }
        if (p.kind == 11)
        {
            auto& harmonics = out.rows[3];
            harmonics.reading = distortionLabel (p);
            harmonics.state = p.qualifier == 2 ? "VARYING" : "";
            harmonics.origin = p.qualifier == 1 || p.qualifier == 2 ? selected.origin : PointId{};
        }
        if (p.kind == 21)
        {
            if (p.count != 3 || p.qualifier > 15) return false;
            entry.reading = dynamicsLabel (p);
            entry.state = p.qualifier ? "VARYING" : "";
        }
        if (p.kind == 19 || p.kind == 26)
        {
            if (p.count != 3 || p.qualifier > 1) return false;
            entry.reading = (p.kind == 19 ? "STEP " : "BURST ") + entry.reading;
            if (p.qualifier) entry.reading << " / " << juce::String (p.levels[0][1], 3) << " ms";
            else entry.state = "UNSETTLED";
        }
        if (p.kind == 13)
        {
            if (p.value < 0. || p.value > 1. || p.qualifier > 3) return false;
            entry.reading = juce::String::fromUTF8 (u8"min γ² ") + juce::String (p.value, 4);
            entry.state = (p.qualifier & 1u) ? "NONLINEAR" : ((p.qualifier & 2u) ? "PARTIAL" : "");
            if (p.qualifier != 0) entry.origin = {};
        }
        if (p.kind != 10 || showDelay)
        {
            ObservedPoint point { selected, p.value, p.low, p.high, true, true, false, varying };
            if (p.kind == 13 || p.kind == 23 || missingGain) point.coherent = false;
            point.trial = p.receipt;
            if (p.kind == 30)
            {
                entry.origin = {}; entry.reading.clear(); entry.trend.clear();
                point.measuredInput = p.measuredInput;
                point.spectrum.assign (p.curve.begin(), p.curve.end());
            }
            if (showDelay)
            {
                if (p.count != 3 || selected.calibration || selected.segments.front().wave != Wave::chirp) return false;
                entry.state = "UNCALIBRATED";
                point.levels = p.levels;
            }
            if (p.kind >= 40 && p.kind <= 42 && ! measured::collectResidual (point, p)) return false;
            if (p.kind == 13 && p.levels[0][2] == 200.) point.levels = p.levels;
            if (p.kind == 19 || p.kind == 26 || p.kind == 21) measured::timeEvidence (point, p);
            if (p.kind == 11)
            {
                point.levels = p.levels; point.levelFocus = p.qualifier;
                (*point.levels)[2][4] = 0.; // consumed protocol state, not a THD observation
            }
            if (p.kind == 14 || p.kind == 16 || p.kind == 17)
            {
                if (p.qualifier > 2) return false;
                point.levels = p.levels;
                point.levelFocus = p.qualifier;
            }
            if (p.kind == 25 && ! p.qualifier) point.coherent = false;
            if (p.kind == 27 || p.kind == 28)
            {
                point.levelFocus = p.qualifier;
                if (p.qualifier != 1) point.coherent = false;
            }
            if (matrix_read::axis (p.kind)) point.coherent = false;
            if (p.kind == 19 || p.kind == 26 || p.kind == 21 || p.kind == 23 || p.kind == 13 || p.kind == 25 || p.kind == 27 || p.kind == 28 || matrix_read::axis (p.kind))
                point.spectrum.assign (p.curve.begin(), p.curve.end());
            if (p.kind == 13) point.coherent = spectral::hasH1 (point);
            if (p.kind == 23) spectral::unpackBands (point, p);
            if ((p.kind == 11 || p.kind == 12) && std::isfinite (p.measuredInput)) point.measuredInput = p.measuredInput;
            if (limitedFloor) upperBounds.push_back ({ point.selection.origin, point.trial });
            out.points.push_back (std::move (point));
            if (p.kind == 13) hypha::signal_product::spectral::qualify (out);
            if (matrix_read::axis (p.kind)) matrix_read::qualify (out);
        }
    }
    if (loadOrdinal && ! acceptLoad (out, loadOrdinal)) return false;
    out.measured = static_cast<int> (p.measured);
    out.decided = static_cast<int> (p.total);
    // A terminal, fully accounted journey is distinct from a user stop.
    // Keep the measured count and PARTIAL reasons; never select a gap.
    out.stage = p.finished ? SessionStage::complete
                           : (p.kind == 15 ? SessionStage::history : SessionStage::measuring);
    out.status = p.finished ? (p.missing ? ("PARTIAL " + juce::String (p.missing)) : juce::String ("COMPLETE"))
                            : juce::String ("CHECKING");
    if (p.finished || waiting)
    {
        static constexpr const char* faults[] { "", "OFFLINE", "THREAD", "LOOKAHEAD", "COUNT", "BLOCK" };
        if (p.finished && reason) out.status << "  CPU STATE UNKNOWN " << faults[reason];
        if (p.finished && (p.gaps & 1u)) out.status << "  HW UNCALIBRATED";
        if (p.gaps & 28u)
        {
            out.status << "  ";
            if (p.gaps & 12u) out.status << "IMD";
            if ((p.gaps & 12u) && (p.gaps & 16u)) out.status << "+";
            if (p.gaps & 16u) out.status << "ALIAS";
            out.status << " BELOW PRE OR VARYING";
        }
    }
    return true;
}
// This is a display copy only. Never expand the six live state-machine
// slots (which keep accepting further observations during a run).
inline void resultLinks (measure_face::AutoSnapshot& view, const std::vector<FloorUse>& upperBounds,
                         void (*expose) (const measure_face::AutoSnapshot&, measure_face::SignalSnapshot&))
{
    using namespace measure_face;
    if (view.stage != SessionStage::complete || ! view.revision || ! view.run || view.rows.size() != 6
        || ! view.measured || view.measured > view.decided) return;
    preferMeasuredToneCard (view);
    // Later timing observations replace the six live summaries. Keep
    // only one entry to the static curve, never one per measured level.
    bool haveStatic = std::any_of (view.rows.begin(), view.rows.end(), [&] (const auto& row)
    {
        const auto* q = view.lookup (row.origin);
        return q && q->selection.recipeCode == 12 && q->selection.locked && ! q->selection.edited && q->trial && ! q->varying
            && q->measuredInput && std::isfinite (*q->measuredInput);
    });
    for (const auto& p : view.points)
    {
        const auto& plan = p.selection;
        if (! p.trial || ! p.selectable() || ! plan.locked || plan.edited) continue;
        juce::String title;
        switch (plan.recipeCode)
        {
            case 10: title = "SYNC"; break;
            case 30:
                if (plan.family == "THD+N" && plan.repeats == 3 && view.lookup (plan.origin) == &p && ! p.varying
                    && p.measuredInput && std::isfinite (*p.measuredInput) && p.spectrum.size() == 32)
                {
                    view.rows.push_back ({ "THD+N", juce::String (p.delta, 2) + " dB", {}, plan.origin, {} });
                    view.rows.push_back ({ "NOISE FLOOR", juce::String (*p.measuredInput, 2) + " dBFS", {}, plan.origin, {} });
                }
                continue;
            case 12:
                if (haveStatic || p.varying || ! p.measuredInput || ! std::isfinite (*p.measuredInput)) continue;
                title = "STATIC";
                break;
            case 13: title = "H1"; break;
            case 19: title = "STEP"; break;
            case 21: title = "RMS"; break;
            case 23: title = "SWEEP"; break;
            case 25: title = "HARMONIC SWEEP"; break;
            case 26: title = "BURST"; break;
            case 40: title = "SMPTE"; break;
            case 41: title = "TWIN"; break;
            case 42: title = "FOLD"; break;
            case 44: title = "CPU"; break;
            default: continue;
        }
        if (view.lookup (plan.origin) != &p
            || std::any_of (view.rows.begin(), view.rows.end(), [&] (const auto& r) { return r.origin == plan.origin; }))
            continue;
        SignalSnapshot selected;
        selected.selection = plan;
        expose (view, selected);
        if (selected.results.empty()) continue;
        const auto& line = selected.results.front();
        if (! line.matches (plan) || line.trial != p.trial || line.revision != view.revision) continue;
        const auto& focus = line.bins[line.focus];
        if (! focus.coherent || focus.missingReason.isNotEmpty() || ! focus.post || ! std::isfinite (*focus.post)) continue;
        InventoryEntry link;
        link.origin = plan.origin;
        link.title = title;
        if (plan.recipeCode == 12)
        {
            if (line.metric != Metric::staticDb || line.unit != "dBFS" || ! focus.pre
                || *focus.pre != *p.measuredInput || ! focus.delta || *focus.delta != p.delta) continue;
            haveStatic = true;
        }
        if (plan.recipeCode == 44) link.state = "P50  n=200";
        else if (plan.recipeCode == 10) link.state = "UNCALIBRATED";
        else if (plan.recipeCode == 13)
        {
            if (p.delta < 0.9) link.state = "NONLINEAR";
            else if (std::any_of (line.bins.begin(), line.bins.end(),
                                  [] (const auto& v) { return ! v.coherent; }))
                link.state = "PARTIAL";
        }
        else if (p.varying) link.state = "VARYING";
        link.reading = juce::String (*focus.post, 3) + " " + line.unit;
        view.rows.push_back (std::move (link));
    }
    // Display copy only. Attach the upper limit to the measurement
    // that used it, not to subsequent rows or a separate floor result.
    const auto usedBound = [&] (const ObservedPoint& p) {
        return std::any_of (upperBounds.begin(), upperBounds.end(), [&] (const FloorUse& stamp) {
            return stamp.origin == p.selection.origin && stamp.trial && stamp.trial == p.trial;
        });
    };
    for (auto& row : view.rows)
    {
        const auto* point = view.lookup (row.origin);
        if (! point) continue;
        bool limited = usedBound (*point);
        if (matrix_read::axis (point->selection.recipeCode))
            for (const auto& other : view.points)
                if (usedBound (other) && (matrix_read::adjacent (other, *point) || matrix_read::adjacent (*point, other)))
                    limited = true;
        if (! limited) continue;
        if (row.state.isNotEmpty()) row.state << " ";
        row.state << juce::String::fromUTF8 (u8"< −144 dBFS");
    }
}
}

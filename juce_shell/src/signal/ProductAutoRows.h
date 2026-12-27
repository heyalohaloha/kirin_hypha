#pragma once
#include "../measure/MeasuredChannel.h"
#include "../HyphaDisplayNumber.h"
#include "ProductTemporalReasons.h"
#include "ProductSignalApi.h"
#include "AutoCpuWindowCount.h"
#include "ProductFloorText.h"
#include "ProductAutoDynamics.h"
#include "ProductMeasurementSeries.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace hypha::signal_product
{
#include "ProductAutoLoad.h"

#include "ProductAutoMetricLabels.h"
#include "ProductAutoRewind.h"
// The SWEEP progress card is a pair of integer bin counts, not a rounded measurement.
inline bool sweepCountRange (double low, double value, double high) noexcept
{
    return std::isfinite (low) && std::isfinite (value) && std::isfinite (high)
        && low >= 0.0 && low <= value && value <= high && high >= 1.0
        && high <= static_cast<double> ((std::numeric_limits<int>::max)())
        && std::trunc (low) == low && std::trunc (value) == value && std::trunc (high) == high;
}

// No result data crosses the realtime callback; this POST's owner gets consumed points only.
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
    if (p.kind == 23 && (p.count != 3 || ! sweepCountRange (p.low, p.value, p.high))) return false;
    // Validate Pink coherence before touching any of the last accepted display rows.
    if (p.kind == 13 && (p.value < 0. || p.value > 1. || p.qualifier > 3)) return false;
    const bool waiting = p.kind >= 37 && p.kind <= 39;
    const bool limitedFloor = (p.gaps & 32u) != 0;
    if (limitedFloor && p.kind != 23 && p.kind != 25 && ! matrix_read::axis (p.kind)) return false;
    const auto loadOrdinal = (p.gaps & 0x7fffffffu) >> 9; const auto reason = (p.gaps >> 6) & 7u;
    if (reason > 5u || (reason != 0) != ((p.gaps & 2u) != 0)
        || (loadOrdinal && (reason || loadOrdinal <= p.ordinal || loadOrdinal > p.total))
        || (! waiting && p.projectionCount)) return false;
    const bool missingGainTakes = (p.kind == 11 || p.kind == 12) && p.levels[2][3] == 1.
        && ((p.levels[2][4] >= 2. && p.levels[2][4] <= 4.) || p.levels[2][4] == 7. || p.levels[2][4] == 8.);
    const bool unsupported = missingGainTakes || waiting || p.kind == 18 || p.kind == 20 || p.kind == 22 || p.kind == 24 || p.kind == 31 || p.kind == 36 || p.kind == 48
        || (p.kind >= 45 && p.kind <= 47 && p.qualifier == 1);
    const auto previous = static_cast<std::uint32_t> (out.measured) + (loadOrdinal ? 1u : 0u);
    const bool rewound = rewindAuto (out, p, upperBounds);
    if (! rewound && out.measured && (out.run != p.session || (unsupported ? p.measured != previous : p.measured <= previous))) return false;
    if (! out.measured)
    {
        upperBounds.clear();
        out.run = p.session;
        out.rows.clear();
        out.compressorEstimate.reset();
        out.compressorEstimateReference = false;
        out.dynamicsGainUnchanged = {};
        for (const auto* title : { "DELAY", "AMPLITUDE", "DYNAMICS", "DISTORTION", "STEREO", "LOUDNESS" })
            out.rows.push_back ({ title, {}, juce::String::fromUTF8 (u8"—"), {}, {} });
    }
    if (out.rows.size() != 6) return false;
    SignalSelection selected;
    selected.origin = { p.session, p.ordinal };
    selected.host = juce::String::fromUTF8 (host.executable);
    selected.format = host.wrapper == 1 ? "AU" : (host.wrapper == 2 ? "VST3" : "AAX");
    selected.sampleRate = host.rate;
    selected.measuredChannels = host.channels;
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
            if (p.count != 3 || ! p.missing || !(bit & p.gaps) || p.projectionCount || p.qualifier > 2) return false;
            // No reproducible excess: do not present an obsolete result.
            out.rows[3].origin = {};
            out.rows[3].reading.clear();
            out.rows[3].trend.clear();
            out.rows[3].state = p.qualifier == 1 ? temporalReason(6) : p.qualifier == 2 ? temporalReason(8) : "BELOW PRE OR VARYING";
            break;
        }
        case 24:
        {
            if (p.count != 3 || ! p.missing) return false;
            if (p.qualifier > 3) return false; auto& entry = out.rows[(p.qualifier & 1u) ? 3 : 1];
            entry.origin = {}; entry.reading.clear(); entry.trend.clear();
            entry.state = p.qualifier >= 2 ? "DELAY UNSTABLE" : "NO INDEPENDENT FLOOR";
            break;
        }
        case 32: case 33: case 34: case 35:
            if (p.frames != 131072 || p.peak != -18. || p.count != 3 || (p.qualifier == 0 && std::none_of(p.curve.begin(),p.curve.end(),[](const auto& r){return r[10]==1.&&spectral::has(r,17);})) || p.qualifier > 31) return false;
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
            entry.measuredChannel = measuredChannel(p.kind, host.channels);
            entry.origin = {}; entry.trend.clear();
            if (p.qualifier & 8u) { entry.state = "UNSETTLED"; entry.reading.clear(); break; }
            const bool spread = (p.qualifier & 2u) != 0;
            entry.state = spread ? "VARYING" : ((p.qualifier & 1u) ? "HISTORY" : "STABLE");
            entry.reading = (spread ? (hypha::display_number::fixedAscii (p.low, 2) + " ... " + hypha::display_number::fixedAscii (p.high, 2))
                                    : hypha::display_number::fixedAscii (p.value, 2)) + " dB";
            break;
        }
        case 16: selected.family = "LOUDNESS"; wave = Wave::pink; row = 5; unit = " LU"; break;
        case 27: case 28: selected.family = "HARMONICS"; row = 3; break;
        case 30: // The scalar and independent floor share this same immutable receipt.
            if (p.count == 3 && p.qualifier == 1 && p.frames == (host.rate > 96000 ? 262144u : host.rate > 48000 ? 131072u : 65536u) && p.peak == -18.
                && std::isfinite (p.measuredInput) && p.hz > 0. && p.hz < host.rate*0.5
                && p.hz == std::round (1000. * p.frames / host.rate) * host.rate / p.frames
                && p.levels[0][2] == std::min (20000., host.rate*0.5) && p.low <= p.value && p.value <= p.high )
            { selected.family = "THD+N"; row = 3; break; }
            if (limit_reading::isBound (p.qualifier)) {
                out.rows[3].origin = {}; out.rows[3].trend.clear();
                out.rows[3].reading = toneLabel (p); out.rows[3].state = "BELOW FLOOR";
                break;
            }
            if (p.qualifier >= 5 && p.qualifier <= 9) {
                out.rows[3].origin = {}; out.rows[3].reading = (p.qualifier == 5 || p.qualifier == 9) ? toneLabel(p) : juce::String();
                out.rows[3].state = p.qualifier == 9 ? distortionNoiseRangeReason() : temporalReason (p.qualifier);
                break;
            }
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
        case 49: // the gain did not follow the level: a measured answer
            if (p.count != 3 || ! std::isfinite (p.value) || std::abs (p.value) > 0.05) return false;
            out.rows[2].origin = {};
            out.rows[2].reading = hypha::display_number::fixedAscii (std::abs (p.value) < 0.005 ? 0.0 : p.value, 2) + " dB";
            out.rows[2].state = "GAIN UNCHANGED";
            if (p.receipt != 0) out.dynamicsGainUnchanged = selected.origin;
            out.rows[2].measuredChannel = measuredChannel(p.kind, host.channels);
            break;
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
            out.rows[2].state = p.qualifier == 2 ? "FINAL NEAR ZERO"
                : p.qualifier ? "NO STABLE BURST" : "NO STABLE STEP";
            break;
        case 18:
        {
            if (p.count != 3 || ! p.missing || p.qualifier > 3
                || ! std::isfinite (p.measuredInput)) return false;
            auto& entry = out.rows[2];
            entry.measuredChannel = measuredChannel(p.kind, host.channels);
            entry.origin = {}; entry.trend.clear();
            entry.state = p.qualifier == 3 ? "STILL MOVING"
                : p.qualifier == 2 ? "TAIL UNREAD"
                : p.qualifier == 1 ? "UNSETTLED" : "NO QUIET REFERENCE";
            entry.reading = p.qualifier == 3 ? hypha::display_number::fixedAscii (p.value, 3) + " dB"
                : p.qualifier == 1 ? hypha::display_number::fixedAscii (p.low, 2) + " ... " + hypha::display_number::fixedAscii (p.high, 2) + " dBFS RMS" : juce::String();
            ObservedPoint missing;
            missing.selection = selected;
            missing.trial = p.receipt;
            missing.measuredInput = p.measuredInput;
            missing.varying = (p.qualifier & 1u) != 0;
            out.points.push_back (std::move (missing));
            break;
        }
        case 17: selected.family = "TRUE PEAK PAIR"; wave = Wave::twoTone; row = 5; unit = " dB"; break;
        case 45: case 46: case 47: // low takes: rows are saved, no card or replay yet
            if (p.count != 3 || p.qualifier > 1 || (p.qualifier == 1 && ! p.missing)) return false; break;
        case 48: // sent, but not readable behind this chain: only this item is missing
        {
            if (! p.missing || p.qualifier >= out.rows.size()) return false;
            auto& entry = out.rows[p.qualifier];
            if (entry.reading.isNotEmpty()) break; // another item of this card was read
            entry.origin = {}; entry.trend.clear();
            entry.state = unreadChannelReason(p.levels[2][4],p.levels[2][3]);
            break;
        }
        default: return false;
    }
    if (missingGainTakes)
    {
        auto& entry = out.rows[row];
        entry.origin = {}; entry.reading.clear();
        entry.state = levelStateText (p.levels[2][4]);
    }
    if (! unsupported && p.kind != 15 && p.kind != 29 && p.kind < 45 && (p.kind != 30 || selected.family == "THD+N"))
    {
        selected.segments.push_back ({ wave, p.hz, 0., p.peak, p.frames, p.seed, channel });
        if (! selected.usable() || out.lookup (selected.origin) != nullptr) return false;
        const bool grid = p.kind == 11 || p.kind == 12;
        const auto gainState = p.levels[2][4]; // core Repeatability, not THD
        if (grid && ! validLevelState(gainState,p.low,p.high)) return false;
        const bool missingGain = grid && gainState >= 2. && gainState != 5. && gainState != 9.;
        const bool residual = p.kind >= 40 && p.kind <= 42;
        const auto residualState = p.levels[0][0];
        if (residual && residualState != 0. && residualState != 1. && residualState != 2.) return false;
        const bool varying = residual ? residualState == 2. : grid ? gainState == 1. || gainState == 5. || gainState == 9. : p.kind == 21 ? (p.qualifier & 15u) != 0
            : (p.kind == 27 || p.kind == 28 || p.kind == 30) ? (p.qualifier == 2 || p.qualifier == 5 || p.qualifier == 9)
            : p.kind != 10 && p.kind != 23 && p.high - p.low > 0.100000000001;
        // True peak is retained in its own observation and saved result, never on the LU card.
        InventoryEntry nonLoudness; auto& entry = (p.kind == 14 || p.kind == 17) ? nonLoudness : out.rows[row];
        entry.measuredChannel = matrix_read::axis(p.kind) ? "" : measuredChannel(p.kind,host.channels);
        // SYNC is a read-only measured loopback view, never a replay.
        const bool showDelay = p.kind == 10 && p.qualifier != 5 && (p.gaps & 1u) != 0;
        if (p.kind != 10 || showDelay) entry.origin = selected.origin;
        // SYNC with no single delay shows what was seen, never one number.
        const bool noSingleDelay = p.kind == 10 && p.qualifier != 0;
        entry.state = p.kind == 10 && p.qualifier == 3 ? "The delay differs by frequency." : p.kind == 10 && p.qualifier == 2 ? "Two arrivals" : varying || noSingleDelay ? "VARYING"
            : (p.kind == 12 && (p.qualifier & 5u) == 5u) ? "NEARLY SETTLED" : "";
        entry.reading = (varying || noSingleDelay ? (hypha::display_number::fixedAscii (p.low, 2) + " ... " + hypha::display_number::fixedAscii (p.high, 2))
                                                   : hypha::display_number::fixedAscii (p.value, 2)) + unit; if (p.kind == 10 && ! (varying || noSingleDelay)) entry.reading = delayText (p.value, p.levels[0][1] == 1.);
        if(p.kind==10&&p.qualifier>=4) {entry.reading.clear();entry.origin={}; entry.state=p.qualifier==5?"DELAY UNSTABLE":"Delay unmeasured";}
        if (missingGain)
        {
            entry.origin = {}; entry.reading.clear();
            entry.state = levelStateText (gainState);
        }
        else if (grid && (gainState == 1. || gainState == 5. || gainState == 9.)) entry.state = temporalReason (static_cast<unsigned>(gainState));
        if (residual)
        {
            entry.reading = measured::residualLabel (p); if (residualState == 2. && p.levels[0][1] != 0.) entry.state = p.levels[0][1]==9.?distortionNoiseRangeReason():temporalReason(p.levels[0][1]==1.?6u:5u);
            if (residualState == 0.)
            {
                entry.origin = {};
                const auto reason = p.levels[0][1];
                if (reason != 0. && reason != 1. && reason != 2.) return false;
                entry.state = reason == 1. ? "BELOW FLOOR" : reason == 2. ? "Noise keeps this from settling on one value." : "NOT MEASURED";
            }
        }
        if (p.kind == 27 || p.kind == 28)
        {
            entry.reading = p.qualifier >= 6 && p.qualifier <= 8 ? juce::String() : hypha::signal_product::toneLabel (p);
            if (p.qualifier != 1 && p.qualifier != 2) entry.origin = {};
            entry.state = p.qualifier == 9 ? distortionNoiseRangeReason()
                : limit_reading::noSingle (p.qualifier) ? temporalReason (p.qualifier)
                : p.qualifier == 2 ? "VARYING" : limit_reading::isBound (p.qualifier) ? "BELOW FLOOR" : "";
        }
        if (p.kind == 25)
            hypha::signal_product::spectral::autoHarmonicCard (entry, p);
        if (p.kind == 23)
        {
            entry.reading = "SWEEP " + juce::String (static_cast<int> (p.value)) + "/" + juce::String (static_cast<int> (p.high));
            entry.state = "CHECKING";
            entry.origin = {};
        }
        if (p.kind == 11)
        {
            auto& harmonics = out.rows[3];
            harmonics.reading = distortionLabel (p);
            harmonics.state = p.qualifier == 2 ? "VARYING" : limit_reading::isBound (p.qualifier) ? "BELOW FLOOR" : "";
            harmonics.origin = p.qualifier == 1 || p.qualifier == 2 ? selected.origin : PointId{};
        }
        if (p.kind == 21)
        {
            if (p.count != 3 || p.qualifier > 1023) return false;
            entry.reading = dynamicsLabel (p);
            // A direction that was not read says so; the other one stands.
            entry.state = (p.qualifier & 16u) ? "ATTACK NOT READ"
                : (p.qualifier & 32u) ? "RELEASE NOT READ" : (p.qualifier & 15u) ? "VARYING" : "";
        }
        if (p.kind == 19 || p.kind == 26)
        {
            if (p.count != 3 || p.qualifier > 1) return false;
            entry.reading = (p.kind == 19 ? "STEP " : "BURST ") + entry.reading;
            if (p.qualifier) entry.reading << " / " << hypha::display_number::fixedAscii (p.levels[0][1], 3) << " ms";
            else entry.state = "UNSETTLED";
        }
        if (p.kind == 13)
        {
            entry.reading = juce::String::fromUTF8 (u8"min γ² ") + hypha::display_number::fixedAscii (p.value, 4);
            // Low coherence is noise, change over time, or distortion: it does not say which.
            entry.state = (p.qualifier & 1u) ? "LOW COHERENCE" : ((p.qualifier & 2u) ? "PARTIAL" : "");
            if (p.qualifier != 0) entry.origin = {};
        }
        if (p.kind != 10 || showDelay)
        {
            ObservedPoint point { selected, p.value, p.low, p.high, true, true, false,
                                  varying || (p.kind == 10 && p.qualifier != 0) };
            if (p.kind == 13 || p.kind == 23 || missingGain || (residual && residualState == 0.)) point.coherent = false;
            point.trial = p.receipt;
            if (grid && (gainState == 1. || gainState == 5. || gainState == 7. || gainState == 8. || gainState == 9.)) point.reason = static_cast<std::uint32_t> (gainState);
            if (p.kind == 30)
            {
                entry.origin = {}; entry.reading.clear(); entry.trend.clear();
                point.measuredInput = p.measuredInput;
                point.levels = p.levels;
                point.spectrum.assign (p.curve.begin(), p.curve.end());
            }
            if (showDelay)
            {
                if (p.count != 3 || selected.calibration || selected.segments.front().wave != Wave::chirp) return false;
                if (p.qualifier == 0) entry.state = "UNCALIBRATED";
                point.levels = p.levels;
            }
            if (p.kind >= 40 && p.kind <= 42 && ! measured::collectResidual (point, p)) return false;
            if (p.kind == 13 && autoCpuHasExpectedBlocks (autoCpuWindowFrames (p.frames, p.levels[1][0]),
                static_cast<std::uint32_t> (p.levels[0][3]), p.levels[0][2])) point.levels = p.levels;
            if (p.kind == 19 || p.kind == 26 || p.kind == 21) measured::timeEvidence (point, p);
            if (p.kind == 11)
            {
                point.levels = p.levels; point.levelFocus = p.qualifier;
                (*point.levels)[2][4] = 0.; // consumed protocol state, not a THD observation
            }
            if (p.kind == 14 || p.kind == 16 || p.kind == 17)
            {
                if (! validLevelQualifier (p.qualifier, p.kind != 16)) return false;
                point.levels = p.levels;
                point.levelFocus = p.qualifier & 3u; point.postClipWarning = (p.qualifier & 4u) != 0;
            }
            if (p.kind == 25 && ! hypha::signal_product::spectral::hasHarmonicPeak (p)) point.coherent = false;
            if (p.kind == 27 || p.kind == 28)
            {
                point.levelFocus = p.qualifier;
                if (p.qualifier != 1) point.coherent = false;
            }
            if (matrix_read::axis (p.kind)) point.coherent = false;
            if (p.kind == 19 || p.kind == 26 || p.kind == 21 || p.kind == 23 || p.kind == 13 || p.kind == 25 || p.kind == 27 || p.kind == 28 || matrix_read::axis (p.kind))
                point.spectrum.assign (p.curve.begin(), p.curve.end());
            if (p.kind == 13)
            {
                point.coherent = spectral::hasH1 (point);
                // Coherence summary remains a warning for SWEEP, not a
                // prohibition on the independently resolved PINK result.
                if (point.coherent) entry.origin = selected.origin;
            }
            if (p.kind == 23) spectral::unpackBands (point, p);
            if ((p.kind == 11 || p.kind == 12) && std::isfinite (p.measuredInput)) point.measuredInput = p.measuredInput;
            if (limitedFloor) upperBounds.push_back ({ point.selection.origin, point.trial });
            out.points.push_back (std::move (point));
            if (p.kind == 13) hypha::signal_product::spectral::qualify (out);
            if (matrix_read::axis (p.kind)) matrix_read::qualify (out);
        }
    }
    if (loadOrdinal || ! out.measured) out.loadUnread = loadOrdinal && ! acceptLoad (out, loadOrdinal);
    if (p.kind == 12 && p.peak == 0. && p.levels[2][3] != 1. && p.levels[2][4] == 0.
        && p.levels[1][4] == 3. && std::isfinite (p.levels[1][0])
        && p.levels[1][0] >= -43. && p.levels[1][0] <= 0.
        && std::isfinite (p.levels[1][1]) && p.levels[1][1] > 1. && p.levels[1][1] <= 50.)
    {
        out.compressorEstimate = std::array<double, 2> { p.levels[1][1], p.levels[1][0] };
        out.compressorEstimateReference = (p.qualifier & 2u) != 0;
    }
    const auto unread = unreadLoad (out, p.finished != 0);
    out.measured = static_cast<int> (p.measured - unread);
    out.decided = static_cast<int> (p.total);
    out.unfound = static_cast<int> (p.unfound);
    out.plannedLeftMs = static_cast<double> (p.remainingMs);
    // A terminal, fully accounted journey is not a user stop: keep the count and the PARTIAL reasons.
    out.stage = p.finished ? SessionStage::complete
                           : (p.kind == 15 ? SessionStage::history : SessionStage::measuring);
    out.status = p.finished ? (p.missing + unread ? ("PARTIAL " + juce::String (p.missing + unread)) : juce::String ("COMPLETE"))
                            : juce::String ("CHECKING");
    finishAutoRow (out, p);
    if (p.finished || waiting)
    {
        static constexpr const char* faults[] { "", "OFFLINE", "THREAD", "LOOKAHEAD", "COUNT", "BLOCK" };
        if (p.finished && (reason || unread)) out.status << "  CPU STATE UNKNOWN " << faults[reason ? reason : 4u];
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
    dynamics_answer::answerCard (view);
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
                    view.rows.push_back ({ "THD+N", hypha::display_number::fixedAscii (p.delta, 2) + " dB", {}, plan.origin, {} });
                    const bool bound = p.levels && (*p.levels)[0][4] == 1.;
                    view.rows.push_back ({ "NOISE FLOOR", bound ? juce::String ("-144.49 dBFS or lower") : hypha::display_number::fixedAscii (*p.measuredInput, 2) + " dBFS", {}, plan.origin, {} });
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
            case 44: title = "PRE to POST time"; break;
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
        if (plan.recipeCode == 44) link.state = "P50  n=" + juce::String (static_cast<int> (p.levels->front()[2]));
        else if (plan.recipeCode == 10) link.state = "UNCALIBRATED";
        else if (plan.recipeCode == 13)
        {
            if (p.delta < std::nextafter (0.9, 0.0)) link.state = "LOW COHERENCE";
            else if (std::any_of (line.bins.begin(), line.bins.end(),
                                  [] (const auto& v) { return ! v.coherent; }))
                link.state = "PARTIAL";
        }
        else if (p.varying) link.state = "VARYING";
        link.reading = hypha::display_number::fixedAscii (*focus.post, 3) + " " + line.unit;
        view.rows.push_back (std::move (link));
    }
    #include "ProductAutoFloorRows.h"
}
}

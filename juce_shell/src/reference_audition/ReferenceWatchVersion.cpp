#include "ReferenceWatchVersion.h"
#include "ReferenceBlauertBands.h"
#include "ReferenceDynamicsRange.h"
#include "ReferenceVisualPreferences.h"
#include "ReferenceVisualTimeline.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
namespace
{
using Packet = ReferenceWatchVersion;
constexpr auto missing = std::numeric_limits<double>::quiet_NaN();
constexpr auto wireMissing = std::numeric_limits<float>::quiet_NaN();
constexpr std::int64_t maxExact = 9'007'199'254'740'991;

float value (double number, double low, double high) noexcept
{ return std::isfinite (number) && number >= low && number <= high ? static_cast<float> (number) : wireMissing; }

double optional (double number, double low, double high) noexcept
{ return std::isfinite (number) && number >= low && number <= high ? number : missing; }

bool setPairRange (Packet& out, const VisualTimeline& timeline, const WatchObservationEnd& observation,
                   std::size_t count, double now) noexcept
{
    const auto& binding = timeline.binding;
    const auto rate = binding.hostRate;
    if (!observation.fresh (now) || !binding.source || rate < 8000 || rate > 384000
        || count < 30 || count > 300) return false;
    const auto length = static_cast<std::int64_t> (count) * (rate / 10);
    const auto total = VisualTimeline::outputSample (binding.source->effectiveSampleFrames(),
        binding.source->audio.sampleRateHz, rate);
    if (observation.sample < length || observation.sample > std::min (total, maxExact)) return false;
    out.fields.pair_range = { observation.sample - length, observation.sample, static_cast<uint32_t> (rate), 1 };
    out.observedAtMs = observation.observedAtMs;
    return true;
}

bool captureTone (Packet& out, const VisualTimeline& timeline, double gain, double now)
{
    const auto& a = timeline.aPairKirin;
    const auto& v = timeline.vPairKirin;
    if (!a || !v || a->frames != v->frames || a->centersHz.size() != 64 || a->centersHz != v->centersHz
        || a->medianDb.size() != 64 || v->medianDb.size() != 64
        || !setPairRange (out, timeline, timeline.watchPairToneEnd, static_cast<std::size_t> (a->frames), now))
        return false;
    out.centers = a->centersHz;
    for (unsigned i = 0; i < 64; ++i)
    {
        out.a[0].push_back (value (a->medianDb[i], -300, 120));
        out.v[0].push_back (value (v->medianDb[i] + gain, -300, 120));
    }
    for (unsigned i = 0; i < 4; ++i)
    {
        out.fields.a_balance_dbfs[i] = optional (a->balanceDb[i], -300, 120);
        out.fields.v_balance_dbfs[i] = optional (v->balanceDb[i] + gain, -300, 120);
    }
    if (out.fields.channels == 2)
    {
        out.fields.a_blauert_db = optional (blauertContrastDb (a->centersHz, a->medianDb), -150, 150);
        out.fields.v_blauert_db = optional (blauertContrastDb (v->centersHz, v->medianDb), -150, 150);
    }
    out.metrics = 1;
    return true;
}

bool ticks (Packet& out, const VisualTimeline& timeline, Packet::Group group, double gain, double now)
{
    const auto& a = timeline.aPairTicks;
    const auto& v = timeline.vPairTicks;
    if (!a || !v || a->size() != v->size() || timeline.pairTickChannels != out.fields.channels
        || !setPairRange (out, timeline, timeline.watchPairTickEnd, a->size(), now)) return false;
    const auto frames = out.fields.pair_range.rate_hz / 10;
    for (std::size_t i = 0; i < a->size(); ++i)
        if ((*a)[i].frames != frames || (*v)[i].frames != frames) return false;
    out.fields.pair_frames_per_tick = frames;
    const auto aValues = aggregateHops (a->data(), a->size(), 1, out.fields.channels);
    const auto vValues = aggregateHops (v->data(), v->size(), 1, out.fields.channels);
    const auto put = [&] (unsigned slot, DynamicsFact fact, double lo, double hi, double shift = 0) {
        std::vector<double> aFacts, vFacts;
        for (std::size_t i = 0; i < a->size(); ++i)
        {
            const auto x = optional (aValues[fact][i], lo, hi);
            const auto y = optional (vValues[fact][i] + shift, lo, hi);
            out.a[slot].push_back (static_cast<float> (x)); out.v[slot].push_back (static_cast<float> (y));
            aFacts.push_back (x); vFacts.push_back (y);
        }
        const auto ra = rangeOf (aFacts), rv = rangeOf (vFacts);
        out.aRange[slot] = { ra.p10, ra.median, ra.p90 };
        out.vRange[slot] = { rv.p10, rv.median, rv.p90 };
    };
    if (group == Packet::stereo)
    {
        put (0, DynamicsFact::width, 0, 150);
        put (1, DynamicsFact::correlation, -1, 1);
        out.metrics = 2;
    }
    else
    {
        put (0, DynamicsFact::crest, 0, 150);
        put (1, DynamicsFact::lufsS, -150, 60, gain);
        put (2, DynamicsFact::attack, -150, 150);
        put (3, DynamicsFact::onset, 0, 1);
        out.metrics = 4;
    }
    return true;
}

double peak (const KirinReferenceVisualBin& bin, int channels) noexcept
{ return channels == 2 ? std::max (bin.peak[0], bin.peak[1]) : bin.peak[0]; }

double rms (const KirinReferenceVisualBin& bin, int channels) noexcept
{
    if (channels == 1) return bin.rms[0];
    return std::sqrt ((bin.rms[0] * bin.rms[0] + bin.rms[1] * bin.rms[1]) / 2);
}

bool captureWhole (Packet& out, const VisualTimeline& timeline, const VisualViewChoice& selection,
            Packet::Group group, double gain)
{
    const auto& b = timeline.binding;
    if (!b.source || !b.overview || !b.overview->waveform) return false;
    const auto& w = *b.overview->waveform;
    const auto& audio = b.source->audio;
    const auto total = b.source->effectiveSampleFrames(), rate = audio.sampleRateHz;
    if (total <= 0 || total > maxExact || rate < 8000 || rate > 384000 || audio.channels < 1 || audio.channels > 2
        || w.framesPerBin <= 0 || w.framesPerBin > std::numeric_limits<uint32_t>::max()
        || timeline.hop != w.framesPerBin) return false;
    const auto count = static_cast<std::size_t> (1 + (total - 1) / w.framesPerBin);
    if (count > 2048 || timeline.bins.size() != count
        || w.samplePeakMillidbfs.size() != static_cast<std::size_t> (audio.channels)
        || w.rmsMillidbfs.size() != static_cast<std::size_t> (audio.channels)) return false;
    for (std::size_t c = 0; c < w.rmsMillidbfs.size(); ++c)
        if (w.samplePeakMillidbfs[c].size() != count || w.rmsMillidbfs[c].size() != count) return false;
    out.fields.source_total_frames = static_cast<uint64_t> (total);
    out.fields.source_rate_hz = static_cast<uint32_t> (rate);
    out.fields.source_frames_per_bin = static_cast<uint32_t> (w.framesPerBin);
    if (selection.valid() && !selection.follow && selection.sourceHash == b.source->sourceFileSha256)
    {
        const auto lo = std::min (static_cast<std::int64_t> (std::floor (selection.start * rate)), total);
        const auto hi = std::min (static_cast<std::int64_t> (std::ceil (selection.end * rate)), total);
        // An explicit selection outside the source must not fall back to all audio.
        if (lo < 0 || hi <= lo) return false;
        out.fields.whole_selection = { lo, hi, out.fields.source_rate_hz, 1 };
    }
    const auto linear = [] (double db) { return std::pow (10.0, db / 20.0); };
    const auto multiplier = linear (gain);
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& pair = timeline.bins[i];
        const auto first = static_cast<std::int64_t> (i) * w.framesPerBin;
        const auto last = std::min (total, first + w.framesPerBin);
        const auto hostFirst = VisualTimeline::outputSample (first, rate, b.hostRate);
        const auto hostLast = VisualTimeline::outputSample (last, rate, b.hostRate);
        const bool valid = pair.pass != 0 && hostFirst >= 0 && hostLast > hostFirst
            && pair.a.frames == static_cast<uint64_t> (hostLast - hostFirst) && pair.b.frames == pair.a.frames;
        const bool current = valid && pair.pass == timeline.pass;
        if (group == Packet::wholeDetail)
        {
            const auto range = out.fields.whole_selection;
            // The summary was measured for a full bin. A boundary bin
            // containing samples outside the selection is not its evidence.
            const bool selected = range.present == 0 || (first >= range.begin && last <= range.end_exclusive);
            out.a[0].push_back (current && selected ? value (pair.a.short_lufs, -150, 60) : wireMissing);
            out.v[0].push_back (current && selected ? value (pair.b.short_lufs + gain, -150, 60) : wireMissing);
            out.a[1].push_back (current && selected ? value (pair.a.crest_db, 0, 150) : wireMissing);
            out.v[1].push_back (current && selected ? value (pair.b.crest_db, 0, 150) : wireMissing);
            continue;
        }
        double sourcePeak = 0.0, energy = 0.0;
        for (std::size_t c = 0; c < w.samplePeakMillidbfs.size(); ++c)
        {
            sourcePeak = std::max (sourcePeak, linear (static_cast<double> (w.samplePeakMillidbfs[c][i]) / 1000.0));
            const auto r = linear (static_cast<double> (w.rmsMillidbfs[c][i]) / 1000.0);
            energy += r * r;
        }
        const auto sourceRms = std::sqrt (energy / audio.channels);
        out.pass.push_back (current ? 1 : valid ? 2 : 0);
        out.a[0].push_back (valid ? value (peak (pair.a, b.channels), 0, 1.0e6) : wireMissing);
        out.a[1].push_back (valid ? value (rms (pair.a, b.channels), 0, 1.0e6) : wireMissing);
        out.v[0].push_back (value ((valid ? peak (pair.b, b.channels) : sourcePeak) * multiplier, 0, 1.0e6));
        out.v[1].push_back (value ((valid ? rms (pair.b, b.channels) : sourceRms) * multiplier, 0, 1.0e6));
    }
    out.metrics = 2;
    return true;
}

void initialise (Packet& out, Packet::Alignment alignment, int channels, double now)
{
    out.fields.alignment = static_cast<uint8_t> (alignment);
    out.fields.channels = static_cast<uint8_t> (channels);
    out.fields.v_gain_db = out.fields.a_blauert_db = out.fields.v_blauert_db = missing;
    std::fill_n (out.fields.a_balance_dbfs, 4, missing);
    std::fill_n (out.fields.v_balance_dbfs, 4, missing);
    for (auto& stats : out.aRange) stats.fill (missing);
    for (auto& stats : out.vRange) stats.fill (missing);
    out.observedAtMs = now;
}
}

std::shared_ptr<const ReferenceWatchVersion> ReferenceWatchVersion::capture (const VisualTimeline* timeline,
    const VisualViewChoice& selection, Group group, Alignment alignment, int channels, double now)
{
    if (channels < 1 || channels > 2) return {};
    auto out = std::make_shared<ReferenceWatchVersion>();
    initialise (*out, alignment == aligned ? aligning : alignment, channels, now);
    if (alignment != aligned || !timeline || !timeline->binding.aligned || timeline->binding.hidden
        || timeline->binding.channels != channels || !timeline->pairedObserving) return out;
    const auto& b = timeline->binding;
    const bool haveTicks = timeline->aPairTicks
        && setPairRange (*out, *timeline, timeline->watchPairTickEnd, timeline->aPairTicks->size(), now);
    const bool haveTone = (!haveTicks || group == tone) && timeline->aPairKirin
        && timeline->aPairKirin->frames > 0
        && setPairRange (*out, *timeline, timeline->watchPairToneEnd, static_cast<std::size_t> (timeline->aPairKirin->frames), now);
    if (!haveTicks && !haveTone) return out;
    const auto db = optional (b.gainDb, -120, 120);
    const bool original = std::isfinite (db) && db == 0.0 && !b.matched;
    auto stateOnly = [&] {
        auto plain = std::make_shared<ReferenceWatchVersion>();
        initialise (*plain, aligned, channels, out->observedAtMs);
        plain->fields.level = b.matched && std::isfinite (db) ? 1 : original ? 2 : 0;
        plain->fields.pair_range = out->fields.pair_range;
        return plain;
    };
    if ((!b.matched && !original) || !std::isfinite (db) || group == state) return stateOnly();
    out->fields.alignment = aligned;
    out->fields.level = b.matched ? 1 : 2;
    out->fields.v_gain_db = db;
    bool ready = false;
    switch (group)
    {
        case Group::tone: ready = captureTone (*out, *timeline, db, now); break;
        case Group::whole: case Group::wholeDetail:
            ready = captureWhole (*out, *timeline, selection, group, db); break;
        case Group::dynamics: case Group::stereo:
            ready = ticks (*out, *timeline, group, db, now); break;
        default: break;
    }
    if (!ready) return stateOnly();
    out->fields.group = static_cast<uint8_t> (group);
    out->fields.total_count = static_cast<uint32_t> (out->a[0].size());
    return out;
}

bool ReferenceWatchVersion::submit (KirinHypha* handle, std::uint64_t reference, std::uint64_t snapshot) const noexcept
{
    auto wire = fields;
    wire.snapshot_revision = snapshot;
    const auto chunk = wire.group == whole || wire.group == wholeDetail ? 192u : wire.group == tone ? 64u : 150u;
    wire.parts = std::max (1u, (wire.total_count + chunk - 1) / chunk);
    if (wire.parts > 11) return false;
    if (!centers.empty()) wire.centers = { centers.data(), centers.size() };
    for (unsigned part = 0; part < wire.parts; ++part)
    {
        wire.part = part; wire.offset = chunk * part;
        const auto count = std::min (chunk, wire.total_count - wire.offset);
        std::array<KirinWatchVersionPair, 4> pairs {};
        for (unsigned i = 0; i < metrics; ++i)
        {
            const auto& x = aRange[i]; const auto& y = vRange[i];
            pairs[i] = { { a[i].data() + wire.offset, count }, { v[i].data() + wire.offset, count },
                part == 0 ? x[0] : missing, part == 0 ? x[1] : missing, part == 0 ? x[2] : missing,
                part == 0 ? y[0] : missing, part == 0 ? y[1] : missing, part == 0 ? y[2] : missing };
        }
        wire.series = metrics == 0 ? nullptr : pairs.data();
        wire.series_count = metrics;
        wire.a_pass = pass.empty() ? nullptr : pass.data() + wire.offset;
        wire.a_pass_count = pass.empty() ? 0 : count;
        if (kirin_hypha_watch_set_reference_version (handle, reference, &wire, sizeof (wire)) != 1) return false;
    }
    return true;
}
}

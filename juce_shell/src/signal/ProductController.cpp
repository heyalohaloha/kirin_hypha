#include "../PluginProcessor.h"
#include "HostBuffer.h"
#include "ProductSpectralSeries.h"
#include "HyphaBuildIdentity.h"
#if JUCE_WINDOWS
 #include <process.h>
#else
 #include <unistd.h>
#endif
extern "C" bool kirin_hypha_signal_identity (KirinHypha*, char*, char*);

namespace
{
bool messageThread() noexcept
{
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    return manager && manager->isThisTheMessageThread();
}
using Selection = hypha::measure_face::SignalSelection;
using Wave = hypha::measure_face::Wave;
Selection offeredPlan (const hypha::signal_product::HostEvidence& host, bool level)
{
    Selection out;
    out.host = juce::String::fromUTF8 (host.executable);
    out.format = host.wrapper == 1 ? "AU" : (host.wrapper == 2 ? "VST3" : "AAX");
    out.plan = level ? 2 : 1;
    out.locked = false;
    out.buffer = host.buffer;
    out.sampleRate = host.rate;
    out.repeats = level ? 1 : 3;
    out.family = level ? "LEVEL" : "LEVEL x FREQ";
    out.segments.push_back ({ Wave::sine, 1000., 0., -18., host.rate, 1, "L/R" });
    return out;
}
bool describe (const Selection& plan, const hypha::signal_product::HostEvidence& host,
               hypha::signal_product::RunSpec& request)
{
    if (! plan.usable() || plan.sampleRate != host.rate || plan.buffer != host.buffer
        || plan.segments.size() != 1 || plan.focus || plan.calibration
        || plan.host != juce::String::fromUTF8 (host.executable)
        || plan.format != (host.wrapper == 1 ? "AU" : (host.wrapper == 2 ? "VST3" : "AAX"))) return false;
    const auto& part = plan.segments.front();
    if (plan.locked && ! plan.edited && plan.origin.valid() && plan.recipeCode >= 11)
    {
        if (part.frames > UINT32_MAX || ! std::isfinite (part.hz)
            || part.peakDbfs < -120. || part.peakDbfs > 0. || ! std::isfinite (part.peakDbfs)) return false;
        request.plan = plan.plan;
        request.program = { plan.plan, part.seed, part.hz, part.peakDbfs, static_cast<std::uint32_t> (part.frames),
                            plan.repeats, 0, plan.recipeCode, plan.programDigest };
        const double ceiling = part.peakDbfs * 100. + (plan.recipeCode == 16 ? 0.5 : 0.);
        request.peakCentidB = static_cast<std::int16_t> (juce::jlimit (-6000., 0., std::ceil (ceiling)));
        return true;
    }
    if (part.channel != "L/R" || part.frames > UINT32_MAX || part.endHz != 0.
        || (part.wave != Wave::sine && part.wave != Wave::pink)
        || part.peakDbfs < -60. || part.peakDbfs > 0. || ! std::isfinite (part.peakDbfs)) return false;
    const auto purpose = plan.family == "LEVEL x FREQ" ? 1u : (plan.family == "LEVEL" ? 2u : 0u);
    if (! purpose) return false;
    request.plan = plan.plan;
    request.program = { plan.plan, part.seed, part.hz, part.peakDbfs, static_cast<std::uint32_t> (part.frames),
                        plan.repeats, part.wave == Wave::sine ? 1u : 2u, purpose };
    request.peakCentidB = static_cast<std::int16_t> (std::ceil (part.peakDbfs * 100.));
    return true;
}
bool sameSelection (const hypha::measure_face::SignalSelection& a, const hypha::measure_face::SignalSelection& b)
{
    if (! a.usable() || ! b.usable() || a.plan != b.plan || a.focus != b.focus || a.locked != b.locked
        || a.programDigest != b.programDigest || a.recipeCode != b.recipeCode
        || a.edited != b.edited || ! (a.origin == b.origin) || a.calibration != b.calibration
        || a.repeats != b.repeats || a.buffer != b.buffer || a.sampleRate != b.sampleRate
        || a.host != b.host || a.format != b.format || a.family != b.family
        || a.segments.size() != b.segments.size()) return false;
    for (size_t i = 0; i < a.segments.size(); ++i)
    {
        const auto& x = a.segments[i]; const auto& y = b.segments[i];
        if (x.wave != y.wave || x.hz != y.hz || x.endHz != y.endHz || x.peakDbfs != y.peakDbfs
            || x.frames != y.frames || x.seed != y.seed || x.channel != y.channel) return false;
    }
    return true;
}
// Publish only committed points of the same physical static sweep.
// Missing bins are not filled from commanded levels or other runs.
void exposeStaticSeries (const hypha::measure_face::AutoSnapshot& source,
                         hypha::measure_face::SignalSnapshot& signal)
{
    using namespace hypha::measure_face;
    signal.results.clear();
    auto& plan = signal.selection;
    if (plan.recipeCode == 23 && ! plan.edited && plan.locked && source.revision)
    {
        const auto* sweep = source.lookup (plan.origin);
        if (sweep && sameSelection (plan, sweep->selection))
            hypha::signal_product::spectral::expose (source, signal, *sweep);
        return;
    }
    if (plan.recipeCode != 12 || plan.edited || ! plan.locked || ! source.revision) return;
    const auto* selected = source.lookup (plan.origin);
    if (! selected || ! sameSelection (plan, selected->selection) || ! selected->trial) return;
    ResultSeries series;
    series.origin = plan.origin;
    series.plan = plan.plan;
    series.trial = selected->trial;
    series.revision = source.revision;
    series.metric = Metric::staticDb;
    series.unit = "dBFS";
    series.reference = "PRE";
    series.band = "1 kHz";
    for (const auto& point : source.points)
    {
        const auto& s = point.selection;
        if (! point.selectable() || s.origin.run != plan.origin.run || s.recipeCode != 12 || s.plan != plan.plan
            || ! point.measuredInput || ! std::isfinite (*point.measuredInput) || ! point.trial || s.edited
            || s.sampleRate != plan.sampleRate || s.buffer != plan.buffer || s.host != plan.host || s.format != plan.format
            || s.segments[s.focus].hz != plan.segments[plan.focus].hz) continue;
        const double pre = *point.measuredInput;
        SampleBin bin;
        bin.x = pre;
        bin.pre = pre;
        bin.coherent = true;
        bin.low = point.low;
        bin.high = point.high;
        if (! point.varying)
        {
            bin.delta = point.delta;
            bin.post = pre + point.delta;
        }
        else
        {
            bin.missingReason = "VARYING";
        }
        series.bins.push_back (bin);
    }
    std::sort (series.bins.begin(), series.bins.end(), [] (const auto& a, const auto& b) { return a.x < b.x; });
    if (! selected->measuredInput || series.bins.empty()) return;
    const auto i = std::find_if (series.bins.begin(), series.bins.end(),
                                [&] (const auto& b) { return b.x == *selected->measuredInput; });
    if (i == series.bins.end()) return;
    series.focus = static_cast<std::size_t> (i - series.bins.begin());
    series.qualified = true;
    if (series.matches (plan)) signal.results.push_back (std::move (series));
}
// No result data crosses the realtime callback. The native registry hands
// the owner of this POST an immutable, consumed point from its exact run.
bool appendAuto (hypha::measure_face::AutoSnapshot& out, const hypha::signal_product::NativeResult& p,
                 const hypha::signal_product::HostEvidence& host)
{
    using namespace hypha::measure_face;
    if (! p.session || ! p.ordinal || ! p.plan || ! p.receipt || ! p.frames || ! p.count
        || ! p.measured || p.measured > p.total || p.total > 16384 || p.missing > p.total - p.measured
        || ! std::isfinite (p.peak) || p.peak > 0 || ! std::isfinite (p.hz) || ! std::isfinite (p.value)
        || ! std::isfinite (p.low) || ! std::isfinite (p.high) || p.low > p.high || p.finished > 1
        || std::none_of (p.digest.begin(), p.digest.end(), [] (auto v) { return v != 0; })) return false;
    if (out.measured && (out.run != p.session || (p.kind != 24 && p.measured <= static_cast<std::uint32_t> (out.measured))
        || (p.kind == 24 && p.measured != static_cast<std::uint32_t> (out.measured)))) return false;
    if (! out.measured)
    {
        out.run = p.session;
        out.rows.clear();
        for (const auto* title : { "DELAY", "AMPLITUDE", "DYNAMICS", "DISTORTION", "STEREO", "LOUDNESS" })
            out.rows.push_back ({ title, {}, juce::String::fromUTF8 (u8"—"), {}, {} });
    }
    if (out.rows.size() != 6) return false;
    Selection selected;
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
        case 24:
            if (p.count != 3 || ! p.missing) return false;
            out.rows[p.qualifier == 1 ? 3 : 1].origin = {};
            out.rows[p.qualifier == 1 ? 3 : 1].reading.clear();
            out.rows[p.qualifier == 1 ? 3 : 1].state = "NO INDEPENDENT FLOOR";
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
            if (p.count != 6 || p.qualifier > 6 || (p.qualifier & 3u) == 3u) return false;
            auto& entry = out.rows[(p.qualifier & 4u) ? 2 : 1];
            entry.origin = {};
            const bool spread = (p.qualifier & 2u) != 0;
            entry.state = spread ? "VARYING" : ((p.qualifier & 1u) ? "HISTORY" : "STABLE");
            entry.reading = (spread ? (juce::String (p.low, 2) + " ... " + juce::String (p.high, 2))
                                    : juce::String (p.value, 2)) + " dB";
            break;
        }
        case 16: selected.family = "LOUDNESS"; wave = Wave::pink; row = 5; unit = " LU"; break;
        case 17: selected.family = "TRUE PEAK PAIR"; wave = Wave::twoTone; row = 5; unit = " dB"; break;
        default: return false;
    }
    if (p.kind != 15 && p.kind != 24)
    {
        selected.segments.push_back ({ wave, p.hz, 0., p.peak, p.frames, p.seed, channel });
        if (! selected.usable() || out.lookup (selected.origin) != nullptr) return false;
        const bool varying = p.kind != 10 && p.kind != 23 && p.high - p.low > 0.100000000001;
        auto& entry = out.rows[row];
        // Safety/Sync are diagnostic, never selectable signal recipes.
        if (p.kind != 10) entry.origin = selected.origin;
        entry.state = varying ? "VARYING" : "";
        entry.reading = (varying ? (juce::String (p.low, 2) + " ... " + juce::String (p.high, 2))
                                  : juce::String (p.value, 2)) + unit;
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
        if (p.kind == 13)
        {
            if (p.value < 0. || p.value > 1. || p.qualifier > 3) return false;
            entry.reading = juce::String::fromUTF8 (u8"min γ² ") + juce::String (p.value, 4);
            entry.state = (p.qualifier & 1u) ? "NONLINEAR" : ((p.qualifier & 2u) ? "PARTIAL" : "");
            if (p.qualifier != 0) entry.origin = {};
        }
        if (p.kind != 10)
        {
            ObservedPoint point { selected, p.value, p.low, p.high, true, true, false, varying };
            if ((p.kind == 13 && p.qualifier) || p.kind == 23) point.coherent = false;
            point.trial = p.receipt;
            if (p.kind == 25 && ! p.qualifier) point.coherent = false;
            if (p.kind == 23 || p.kind == 13 || p.kind == 25)
                point.spectrum.assign (p.curve.begin(), p.curve.end());
            if ((p.kind == 11 || p.kind == 12) && std::isfinite (p.measuredInput)) point.measuredInput = p.measuredInput;
            out.points.push_back (std::move (point));
            if (p.kind == 13) hypha::signal_product::spectral::qualify (out);
        }
    }
    out.measured = static_cast<int> (p.measured);
    out.decided = static_cast<int> (p.total);
    out.stage = p.finished ? (p.missing ? SessionStage::stopped : SessionStage::complete)
                           : (p.kind == 15 ? SessionStage::history : SessionStage::measuring);
    out.status = p.finished ? (p.missing ? ("PARTIAL " + juce::String (p.missing)) : juce::String ("COMPLETE"))
                            : juce::String ("CHECKING");
    return true;
}
}
void KirinHyphaProcessorBase::serviceProductSignal()
{
    using namespace hypha::signal_product;
    EndpointIdentity e {};
    RunSpec request {};
    auto& h = e.host;
    // Report only the first directly observed obstruction. This does not
    // grant permission, and cannot replace a stop or an outstanding tail.
    const char* reason = "BLOCKED HOST";
    const auto observe = [&]() -> bool {
        if (! writesEnabled.load() || ! signalMeasureCallback.passiveBlocks.read (
            h, hypha::live_compare::callbackWallNanos())) return false;
        e.post = role == Role::Post;
       #if JUCE_WINDOWS
        e.process = static_cast<std::uint32_t> (_getpid());
       #else
        e.process = static_cast<std::uint32_t> (getpid());
       #endif
        if (! productHost.complete()) productHost = hypha::host_identity::currentForMeasure (h.wrapper == 3);
        if (! put (h.os, productHost.osBuild) || ! put (h.arch, productHost.processArchitecture)
            || ! put (h.executable, productHost.name) || ! put (h.version, productHost.exactVersion)
            || ! put (e.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString)) return false;
        reason = "BLOCKED BUFFER";
        const auto buffer = readHostBuffer (h, nativeHostContext.reaper);
        if (! buffer.valid || ! buffer.frames || buffer.generation != h.prepare) return false;
        signalMeasureCallback.observedHostAt (buffer.observedAtNs);
        h.buffer = buffer.frames;
        h.deviceIdentity = buffer.deviceIdentity;
        e.route = buffer.route; e.topology = buffer.topology;
        reason = "BLOCKED IDENTITY";
        {
            const juce::ScopedTryLock guard (handleLock);
            if (! guard.isLocked() || ! hyphaHandle || ! kirin_hypha_signal_identity (
                hyphaHandle, e.project, e.instance)) return false;
        }
        // A separate master-track instance observes its input only.
        // Its own mode and pairing state must not create another request.
        if (! e.post || e.route == 2) return true;
        const auto mode = measureModePreference();
        if (mode != 0 && mode != 2) return false;
        reason = "BLOCKED PAIR";
        hypha::local_blind::ExactPairBinding binding;
        if (! localBlindPairBinding (binding) || ! put (request.project, juce::String (binding.projectHash))
            || ! put (request.preId, juce::String (binding.preInstanceId))) return false;
        request.pair = binding.generation;
        request.revision = productRevision;
        request.automatic = mode == 0;
        request.plan = productRevision;
        // AUTO includes the full 0 dBFS grid; authorization still starts at
        // the 200 ms -60 dBFS witness and never skips an intermediate level.
        request.peakCentidB = request.automatic ? 0 : -1800;
        auto& signalPlan = productSnapshot.signal;
        if (signalPlan.plans.empty() || signalPlan.plans.front().sampleRate != h.rate
            || signalPlan.plans.front().buffer != h.buffer
            || signalPlan.plans.front().host != juce::String::fromUTF8 (h.executable))
        {
            signalPlan.plans = { offeredPlan (h, false), offeredPlan (h, true) };
            productPlan = signalPlan.plans.front();
            signalPlan.selection = *productPlan;
            signalPlan.results.clear();
            productSnapshot.automatic.revision = ++productSnapshotRevision;
        }
        reason = "BLOCKED PLAN";
        if (mode == 2 && (! productPlan || ! describe (*productPlan, h, request))) return false;
        return true;
    };
    const bool valid = observe();
    if (! valid) signalMeasureCallback.observedHostAt (0);
    signalMeasureCallback.service (valid ? e : EndpointIdentity {}, valid && e.post && e.route != 2 ? &request : nullptr);
    if (role != Role::Post) return;
    using Stage = hypha::measure_face::SessionStage;
    auto& result = productSnapshot.automatic;
    auto& signal = productSnapshot.signal;
    Status state {};
    const bool present = signalMeasureCallback.inspectCurrent (state) && state.available;
    if (! present || state.generation != productRequested) productRequested = 0;
    NativeResult point {};
    if (valid && request.automatic && signalMeasureCallback.takeResult (point))
    {
        if (point.plan == request.plan && point.generation == request.pair && appendAuto (result, point, h))
        {
            signal.status = result.status;
            result.revision = ++productSnapshotRevision;
        }
        return;
    }
    if (valid && ! request.automatic && productPlan && signalMeasureCallback.takeResult (point))
    {
        if (point.kind == 15 && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.qualifier ? Stage::complete : Stage::stopped;
            result.status = signal.status = hypha::signal_product::spectral::order (point);
            result.revision = ++productSnapshotRevision;
            return;
        }
        if ((point.kind == 13 || point.kind == 14) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = Stage::stopped;
            result.status = signal.status = point.kind == 14 ? juce::String ("PARTIAL NO INDEPENDENT FLOOR")
                : juce::String ("PARTIAL NEED PINK");
            result.revision = ++productSnapshotRevision;
            return;
        }
        const bool varying = point.kind == 2;
        if (point.kind && point.kind <= 7 && std::isfinite (point.value)
            && point.count == productPlan->repeats && point.plan == productPlan->plan)
        {
            auto observed = *productPlan;
            observed.origin = { point.run, point.receipt };
            observed.locked = true;
            result.stage = Stage::complete;
            if (! productPlan->origin.valid() || ! result.lookup (productPlan->origin))
            {
                result.run = point.run;
                result.points = { { observed, point.value, point.low, point.high, true, true, false, varying } };
                result.measured = result.decided = 1;
            }
            result.status = signal.status = varying
                ? juce::String (point.low, 2) + " ... " + juce::String (point.high, 2) + " dB"
                : juce::String (point.value, 2) + (point.kind == 4 ? " samples" : ((point.kind == 3 || point.kind == 5) ? " LU" : " dB"));
            if (point.kind == 7)
                result.status = signal.status =
                    juce::String::fromUTF8 (u8"min γ² ") + juce::String (point.value, 4)
                    + ((point.qualifier & 1u) ? "  NONLINEAR" : ((point.qualifier & 2u) ? "  PARTIAL" : ""));
            if (! varying && ! productPlan->edited && productPlan->locked && productPlan->origin.valid())
                if (const auto* old = result.lookup (productPlan->origin);
                    old && ! old->varying && sameSelection (old->selection, *productPlan)
                    && (point.kind == 1 || point.kind == 6) && std::abs (point.value - old->delta) + 1.e-12 >= 0.05)
                    result.status = signal.status = "CHANGED " + juce::String (old->delta, 2) + " / " + signal.status;
            result.revision = ++productSnapshotRevision;
            return;
        }
    }
    if (valid && result.stage == Stage::stopped && result.status.startsWith ("PARTIAL ")
        && (! present || (! state.started && ! state.revoked))) return;
    if (valid && result.stage == Stage::complete && (! present || (! state.started && ! state.revoked))) return;
    Stage stage = Stage::idle;
    juce::String label;
    if (present)
    {
        if (state.tail)          { label = "TAIL ACTIVE"; stage = Stage::stopped; }
        else if (state.revoked)  { label = "STOP";        stage = Stage::stopped; }
        else if (state.owns)     { label = "POST MUTE";   stage = Stage::measuring; }
        else if (state.started)  { label = "CHECKING";    stage = Stage::preparing; }
        else if (state.ready)    { label = "PRESS"; }
        else                     { label = "STANDBY"; }
        label << " " << static_cast<int> (state.stage) << juce::String::fromUTF8 (" · ")
              << juce::String (state.level / 100.0, state.level % 100 ? 2 : 0) << " dBFS";
    }
    else if (result.run)
    {
        stage = Stage::stopped;
        label = "STOP";
    }
    const auto mode = measureModePreference();
    if (stage == Stage::idle && (mode == 0 || mode == 2) && (! valid || e.route != 2))
    {
        if (! valid) label = reason;
        else if (outputStates() != 0) label = "BLOCKED OUTPUT";
        else if (! present) label = "BLOCKED ADMISSION";
    }
    if (result.stage == stage && result.status == label && signal.status == label) return;
    result.status = label;
    signal.status = label;
    result.stage = stage;
    result.revision = ++productSnapshotRevision;
}
void KirinHyphaProcessorBase::prepareProductPlan (const hypha::measure_face::SignalSelection& plan)
{
    if (! messageThread() || role != Role::Post || ! plan.usable() || productRevision == UINT64_MAX) return;
    if (productPlan && sameSelection (plan, *productPlan)) return;
    signalMeasureCallback.invalidateForNativeRelease();
    if (! plan.origin.valid() || productSnapshot.automatic.run != plan.origin.run) productSnapshot.automatic = {};
    productPlan = plan;
    productSnapshot.signal.selection = plan;
    productSnapshot.signal.viewingPlan = true;
    exposeStaticSeries (productSnapshot.automatic, productSnapshot.signal);
    ++productRevision;
    productSnapshot.automatic.revision = ++productSnapshotRevision;
    requestServiceTimer();
}
bool KirinHyphaProcessorBase::requestProductMeasurement (const hypha::measure_face::ProductRequest& request)
{
    if (! messageThread() || role != Role::Post || ! request.generation || productRequested
        || request.generation != signalUserGeneration() || request.automatic != (measureModePreference() == 0)
        || (! request.automatic && (! request.signal || ! productPlan || ! sameSelection (*request.signal, *productPlan)))
        || (request.automatic && request.signal)) return false;
    if (! handleSignalUserAction (hypha::signal_measure::NativeCallback::UserAction::start, request.generation))
        return false;
    productRequested = request.generation;
    auto& result = productSnapshot.automatic;
    const bool replay = ! request.automatic && productPlan && productPlan->origin.valid()
        && productPlan->origin.run == result.run && result.lookup (productPlan->origin);
    if (! replay)
    {
        result = {};
        result.run = productRequested;
        if (request.automatic && productPlan && productPlan->origin.valid() && ! productSnapshot.signal.plans.empty())
        {
            productPlan = productSnapshot.signal.plans.front();
            productSnapshot.signal.selection = *productPlan;
            productSnapshot.signal.results.clear();
        }
    }
    result.status = productSnapshot.signal.status = "CHECKING";
    result.stage = hypha::measure_face::SessionStage::preparing;
    result.revision = ++productSnapshotRevision;
    return true;
}
bool KirinHyphaProcessorBase::readProductSnapshots (
    hypha::measure_face::AutoSnapshot& automatic, hypha::measure_face::SignalSnapshot& signal)
{
    if (! messageThread() || role != Role::Post || productReadRevision == productSnapshot.automatic.revision)
        return false;
    automatic = productSnapshot.automatic;
    signal = productSnapshot.signal;
    productReadRevision = automatic.revision;
    return true;
}

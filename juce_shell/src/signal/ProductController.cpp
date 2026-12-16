#include "../PluginProcessor.h"
#include "HostBuffer.h"
#include "ProductAdmissionDiag.h"
#include "ProductLevelSeries.h"
#include "ProductFile.h"
#include <set>
#include "ProductToneGroup.h"
#include "ProductStereoSeries.h"
#include "ProductMeasurementSeries.h"
#include "ProductAutoRows.h"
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
// An explicit marker in per-user Application Data enables only this local
// diagnostic. No project IDs, file paths, content or account data are written.
const juce::File& admissionLog()
{
    static const auto path = [] {
        const auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("Kirin Hypha").getChildFile ("Diagnostics");
        return dir.getChildFile ("enable-auto-admission").existsAsFile()
            ? dir.getChildFile ("auto-admission.tsv") : juce::File {};
    }();
    return path;
}

void appendAdmissionDiagnostic (const juce::File& log, const char* why,
    const hypha::signal_product::EndpointIdentity* pre,
    const hypha::signal_product::EndpointIdentity* post,
    const hypha::signal_product::Status& state, bool statusKnown,
    const hypha::signal_product::RunSpec& request)
{
    using namespace hypha::signal_product;
    const auto side = [] (const EndpointIdentity* id) -> juce::String {
        if (! id || ! id->process) return "-";
        const auto exe = juce::String::fromUTF8 (id->host.executable).toLowerCase();
        const auto host = exe.startsWith ("logic pro") ? "Logic Pro" : exe.startsWith ("reaper") ? "REAPER"
            : exe.startsWith ("cubase") ? "Cubase" : exe.startsWith ("pro tools") ? "Pro Tools" : "Other";
        const auto ver = juce::String::fromUTF8 (id->host.version).retainCharacters ("0123456789. ()").substring (0, 48);
        juce::String result;
        return result << static_cast<juce::int64> (id->process) << ";" << host << ";" << ver << ";"
            << int (id->host.wrapper) << "/" << id->host.rate << "/" << id->host.buffer << "/"
            << id->host.frames << "/" << int (id->host.channels) << "/" << int (id->host.precision)
            << ";" << int (id->route) << "/" << juce::String (static_cast<juce::int64> (id->topology));
    };
    // One line; a missing side/status is explicitly unknown, never 0-as-fact.
    juce::String row;
    row << juce::Time::getCurrentTime().toISO8601 (true) << "\t" << why
        << "\tpre=" << side (pre) << "\tpost=" << side (post)
        << "\tpair/plan=" << juce::String (static_cast<juce::int64> (request.pair)) << "/"
        << juce::String (static_cast<juce::int64> (request.plan)) << "\tavailable/generation/ready=";
    if (statusKnown)
        row << int (state.available) << "/" << juce::String (static_cast<juce::int64> (state.generation))
            << "/" << int (state.ready);
    else row << "-/-/-";
    if (log.getSize() < 262144) log.appendText (row + "\n");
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
bool isNoiseResult (const Selection& p) { return p.recipeCode == 30 || p.family == "THD+N"; }
bool describe (const Selection& plan, const hypha::signal_product::HostEvidence& host,
               hypha::signal_product::RunSpec& request)
{
    if (plan.passive() || ! plan.usable() || plan.sampleRate != host.rate || plan.buffer != host.buffer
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
#include "ProductStaticSeries.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "ProductAutoExport.h"
#endif
}
void KirinHyphaProcessorBase::serviceProductSignal()
{
    using namespace hypha::signal_product;
    EndpointIdentity e {};
    RunSpec request {};
    // serviceProductSignal is driven by the existing message-thread timer.
    // Do not add I/O to callbacks or to any registry lock.
    const auto* log = messageThread() ? &admissionLog() : nullptr;
    std::optional<admission_diag::Scope> diagnostic;
    if (log && *log != juce::File {}) diagnostic.emplace();
    auto& h = e.host;
    // Report only the first directly observed obstruction. This does not
    // grant permission, and cannot replace a stop or an outstanding tail.
    bool readingNoise = false;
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
        readingNoise = mode == 2 && productPlan && isNoiseResult (*productPlan);
        if (mode == 2 && (! productPlan || ! describe (*productPlan, h, request))) return false;
        return true;
    };
    const bool valid = observe();
    if (! valid) signalMeasureCallback.observedHostAt (0);
    signalMeasureCallback.service (valid ? e : EndpointIdentity {}, valid && e.post && e.route != 2 ? &request : nullptr);
    if (role != Role::Post)
    {
        if (diagnostic)
        {
            const auto why = diagnostic->first;
            const bool failedLookup = why && juce::StringRef (why) != "PRE_NOT_ASSIGNED";
            if (signalMeasureCallback.firstAdmissionDiagnostic (
                    { h.prepare, h.clockEpoch, 0, 0, 0, 0 }, failedLookup))
                appendAdmissionDiagnostic (*log, why, &e, nullptr, {}, false, request);
        }
        return;
    }
    using Stage = hypha::measure_face::SessionStage;
    auto& result = productSnapshot.automatic;
    auto& signal = productSnapshot.signal;
    Status state {};
    const bool statusKnown = signalMeasureCallback.inspectCurrent (state);
    const bool present = statusKnown && state.available;
    if (diagnostic)
    {
        const auto mode = measureModePreference();
        const bool rejected = (mode == 0 || mode == 2) && e.route != 2 && outputStates() == 0
            && (! valid || ! present);
        if (signalMeasureCallback.firstAdmissionDiagnostic (
                { h.prepare, h.clockEpoch, request.pair, request.plan, productRevision, mode }, rejected))
            appendAdmissionDiagnostic (*log, ! valid ? reason
                : diagnostic->first ? diagnostic->first : "STATUS_UNAVAILABLE",
                diagnostic->peer(), &e, state, statusKnown, request);
    }
    if (! present || state.generation != productRequested) productRequested = 0;
    NativeResult point {};
    if (valid && request.automatic && signalMeasureCallback.takeResult (point))
    {
        if (point.plan == request.plan && point.generation == request.pair && appendAuto (result, point, h, productSnapshot.upperBounds))
        {
            signal.status = result.status;
            result.revision = ++productSnapshotRevision;
            hypha::signal_product::measured::reportTrends (result, point.kind, exposeStaticSeries);
           #if ! KIRIN_HYPHA_PRE_DISPLAY
            auto file = takeFilePart (signalMeasureCallback.fileSerial());
            if (kirin_hypha_auto_accept (measureDisplayOwner, file.release(), point.session, point.ordinal,
                    point.run, point.plan, point.generation, point.receipt, point.finished) && point.finished)
                freezeAutoFile (measureDisplayOwner, result, false);
           #endif
        }
        return;
    }
    if (valid && ! request.automatic && productPlan && signalMeasureCallback.takeResult (point))
    {
        if (point.kind >= 40 && point.kind <= 43 && point.count == 3 && point.plan == productPlan->plan && point.generation == request.pair)
        {
            result.revision = ++productSnapshotRevision;
            return hypha::signal_product::measured::replayResidual (result, signal, point, *productPlan, sameSelection);
        }
        if ((point.kind == 32 || point.kind == 36) && point.count == 3 && point.plan == productPlan->plan)
        {
            // One replayed axis by itself does not requalify the other three.
            result.stage = Stage::stopped;
            result.status = signal.status = point.kind == 36 ? "PARTIAL NO STEREO FLOOR" : "PARTIAL NEED MATCHED AXIS";
            if (point.gaps & 32u) signal.status = result.status += juce::String::fromUTF8 (u8"  < −144 dBFS");
            result.revision = ++productSnapshotRevision;
            return;
        }
        if ((point.kind == 27 || point.kind == 31) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.kind == 31 ? Stage::stopped : Stage::complete;
            result.status = signal.status = hypha::signal_product::toneLabel (point);
            result.revision = ++productSnapshotRevision;
            return;
        }
        if (point.kind == 15 && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.qualifier ? Stage::complete : Stage::stopped;
            result.status = signal.status = hypha::signal_product::spectral::order (point);
            if (point.gaps & 32u) signal.status = result.status += juce::String::fromUTF8 (u8"  < −144 dBFS");
            result.revision = ++productSnapshotRevision;
            return;
        }
        if ((point.kind == 13 || point.kind == 14) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = Stage::stopped;
            result.status = signal.status = point.kind == 14 ? juce::String ("PARTIAL NO INDEPENDENT FLOOR")
                : juce::String ("PARTIAL NEED PINK");
            if (point.gaps & 32u) signal.status = result.status += juce::String::fromUTF8 (u8"  < −144 dBFS");
            result.revision = ++productSnapshotRevision;
            return;
        }
        auto publishTime = [&] (bool trusted, auto publish)
        {
            signal.results.clear();
            if (trusted && point.receipt && point.generation == request.pair && sameSelection (signal.selection, *productPlan))
            {
                if (const auto* old = result.lookup (productPlan->origin);
                    old && old->trial != point.receipt && sameSelection (old->selection, *productPlan))
                {
                    auto observed = *old;
                    observed.trial = point.receipt; observed.varying = false;
                    observed.low = point.low; observed.high = point.high; observed.delta = point.value;
                    observed.spectrum.assign (point.curve.begin(), point.curve.end());
                    hypha::signal_product::measured::timeEvidence (observed, point);
                    publish (result, signal, observed);
                }
            }
        };
        if ((point.kind == 11 || point.kind == 12) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.kind == 12 ? Stage::stopped : Stage::complete;
            result.status = signal.status = point.kind == 12 ? juce::String ("PARTIAL NO RESOLVED TRANSITION") : dynamicsLabel (point);
            result.revision = ++productSnapshotRevision;
            publishTime (point.kind == 11 && ! point.qualifier && productPlan->recipeCode == 21,
                         hypha::signal_product::measured::envelopeSeries);
            return;
        }
        if ((point.kind == 9 || point.kind == 10) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.kind == 10 ? Stage::stopped : Stage::complete;
            const bool burst = productPlan->recipeCode == 26;
            juce::String info = burst ? "PARTIAL NO STABLE BURST" : "PARTIAL NO STABLE STEP";
            if (point.kind == 9)
            {
                info = juce::String (burst ? "BURST " : "STEP ") + juce::String (point.value, 3) + " %";
                if (point.qualifier == 1) info << " / " << juce::String (point.levels[0][1], 3) << " ms";
                else info << " UNSETTLED";
            }
            result.status = signal.status = info;
            result.revision = ++productSnapshotRevision;
            publishTime (point.kind == 9 && (burst || productPlan->recipeCode == 19)
                         && point.high - point.low <= 0.100000000001, hypha::signal_product::measured::timeSeries);
            return;
        }
        if (point.kind == 8 && point.count == 3 && point.plan == productPlan->plan && point.qualifier <= 1
            && std::isfinite (point.low) && std::isfinite (point.high) && point.low <= point.high)
        {
            result.stage = Stage::stopped;
            result.status = signal.status = point.qualifier
                ? "PARTIAL UNSETTLED " + juce::String (point.low, 2) + " ... " + juce::String (point.high, 2) + " dBFS RMS"
                : juce::String ("PARTIAL NO QUIET REFERENCE");
            result.revision = ++productSnapshotRevision;
            return;
        }
        const bool varying = point.kind == 2
            || ((point.kind == 5 || point.kind == 6) && point.high - point.low > 0.100000000001);
        if (point.kind && point.kind <= 7 && std::isfinite (point.value)
            && point.count == productPlan->repeats && point.plan == productPlan->plan)
        {
            auto observed = *productPlan;
            observed.origin = { point.run, point.receipt };
            observed.locked = true;
            result.stage = Stage::complete;
            if (! productPlan->origin.valid() || ! result.lookup (productPlan->origin))
            {
                result.fileToken = 0;
                result.run = point.run;
                result.points = { { observed, point.value, point.low, point.high, true, true, false, varying } };
                result.measured = result.decided = 1;
            }
            result.status = signal.status = varying
                ? juce::String (point.low, 2) + " ... " + juce::String (point.high, 2) + (point.kind == 5 ? " LU" : " dB")
                : juce::String (point.value, 2) + (point.kind == 4 ? " samples" : ((point.kind == 3 || point.kind == 5) ? " LU" : " dB"));
            if ((point.kind == 1 || point.kind == 2) && productPlan->family == "LEVEL x FREQ")
                result.status = signal.status = result.status + " / " + distortionLabel (point);
            if (point.kind == 7)
                result.status = signal.status =
                    juce::String::fromUTF8 (u8"min γ² ") + juce::String (point.value, 4)
                    + ((point.qualifier & 1u) ? "  NONLINEAR" : ((point.qualifier & 2u) ? "  PARTIAL" : ""));
            if ((point.kind == 5 || point.kind == 6) && point.qualifier <= 2 && productPlan->origin.valid())
            {
                auto* previous = result.lookup (productPlan->origin);
                if (previous && sameSelection (previous->selection, *productPlan))
                {
                    auto recent = *previous;
                    recent.trial = point.receipt; recent.levels = point.levels; recent.levelFocus = point.qualifier;
                    recent.low = point.low; recent.high = point.high; recent.delta = point.value;
                    recent.varying = point.high - point.low > 0.100000000001;
                    signal.results.clear();
                    if (! appendLevelSeries (signal, recent, productSnapshotRevision + 1)) signal.results.clear();
                }
            }
            if (! varying && ! productPlan->edited && productPlan->locked && productPlan->origin.valid())
                if (const auto* old = result.lookup (productPlan->origin);
                    old && ! old->varying && sameSelection (old->selection, *productPlan)
                    && (point.kind == 1 || point.kind == 6) && std::abs (point.value - old->delta) + 1.e-12 >= 0.05)
                    result.status = signal.status = "CHANGED " + juce::String (old->delta, 2) + " / " + signal.status;
            result.revision = ++productSnapshotRevision;
            return;
        }
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // A brief handoff with no active lease is not evidence of a stop.
    const bool explicitStop = signalMeasureCallback.takeFileStop();
    if (result.measured && ! result.fileToken && (explicitStop || state.revoked || ! valid
        || (present && ! state.started && state.stage == 1 && state.generation != result.run)))
    {
        freezeAutoFile (measureDisplayOwner, result, true);
        if (result.fileToken) result.revision = ++productSnapshotRevision;
    }
   #endif
    if (valid && result.stage == Stage::stopped && result.status.startsWith ("PARTIAL ")
        && (! present || (! state.started && ! state.revoked))) return;
    if (valid && result.stage == Stage::complete && (! present || (! state.started && ! state.revoked))) return;
    if (readingNoise && ! present && result.stage == Stage::complete && result.lookup (productPlan->origin)) return;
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
        if (state.witnessTrip == WitnessObservation::heard) label << " / LEAK";
        if (state.witnessTrip == WitnessObservation::invalid) label << " / STATE UNKNOWN";
        if (! state.stage && state.ready) label = "PRESS BODY";
        else if (state.stage)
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
    if (! messageThread() || role != Role::Post || productRevision == UINT64_MAX) return;
    const auto* origin = productSnapshot.automatic.lookup (plan.origin);
    const bool noise = isNoiseResult (plan) || (origin && isNoiseResult (origin->selection));
    if (noise && (! origin || productSnapshot.automatic.stage != hypha::measure_face::SessionStage::complete
                  || ! sameSelection (origin->selection, plan)))
    {
        if (productSnapshot.signal.results.empty()) return;
        productSnapshot.signal.results.clear();
        productSnapshot.automatic.revision = ++productSnapshotRevision;
        return;
    }
    if (! plan.usable() || (productPlan && sameSelection (plan, *productPlan) && (! noise || ! productSnapshot.signal.results.empty()))) return;
    signalMeasureCallback.invalidateForNativeRelease();
    if (! plan.origin.valid() || productSnapshot.automatic.run != plan.origin.run) productSnapshot.automatic = {};
    productPlan = plan;
    productSnapshot.signal.selection = plan;
    productSnapshot.signal.viewingPlan = ! noise;
    ++productRevision;
    productSnapshot.automatic.revision = ++productSnapshotRevision;
    exposeStaticSeries (productSnapshot.automatic, productSnapshot.signal);
    requestServiceTimer();
}
bool KirinHyphaProcessorBase::requestProductMeasurement (const hypha::measure_face::ProductRequest& request)
{
    if (! messageThread() || role != Role::Post || ! request.generation || productRequested
        || request.generation != signalUserGeneration() || request.automatic != (measureModePreference() == 0)
        || (! request.automatic && (! request.signal || ! productPlan || productPlan->passive()
                                   || ! sameSelection (*request.signal, *productPlan)))
        || (request.automatic && request.signal)) return false;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::signal_product::Status before {};
    const bool first = request.automatic && signalMeasureCallback.inspectCurrent (before)
        && before.stage == 1 && before.generation == request.generation;
   #endif
    if (! handleSignalUserAction (hypha::signal_measure::NativeCallback::UserAction::start, request.generation))
        return false;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (first)
    {
        signalMeasureCallback.takeFileStop();
        const auto name = pairName();
        hypha::signal_product::kirin_hypha_auto_begin (measureDisplayOwner, request.generation,
                                                       name.toRawUTF8(), name.getNumBytesAsUTF8());
    }
   #endif
    productRequested = request.generation;
    auto& result = productSnapshot.automatic;
    const bool replay = ! request.automatic && productPlan && productPlan->origin.valid()
        && productPlan->origin.run == result.run && result.lookup (productPlan->origin);
    if (! replay)
    {
        result = {};
        productSnapshot.upperBounds.clear();
        result.run = productRequested;
        if (request.automatic && productPlan && productPlan->origin.valid() && ! productSnapshot.signal.plans.empty())
        {
            productPlan = productSnapshot.signal.plans.front();
            productSnapshot.signal.selection = *productPlan;
        }
    }
    // No completed curve describes the new pending measurement.
    productSnapshot.signal.results.clear();
    result.status = productSnapshot.signal.status = "CHECKING";
    result.stage = hypha::measure_face::SessionStage::preparing;
    result.revision = ++productSnapshotRevision;
    return true;
}
bool KirinHyphaProcessorBase::readProductSnapshots (
    hypha::measure_face::AutoSnapshot& automatic, hypha::measure_face::SignalSnapshot& signal)
{
    if (! messageThread() || role != Role::Post
        || (productReadRevision == productSnapshot.automatic.revision
            && (automatic.revision == productReadRevision || (! productSnapshot.automatic.fileToken
                && ! productSnapshot.automatic.status.startsWith ("PRESS ")))))
        return false;
    automatic = productSnapshot.automatic;
    hypha::signal_product::resultLinks (automatic, productSnapshot.upperBounds, exposeStaticSeries);
    signal = productSnapshot.signal;
    productReadRevision = automatic.revision;
    return true;
}

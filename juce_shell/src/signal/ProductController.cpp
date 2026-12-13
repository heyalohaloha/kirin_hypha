#include "../PluginProcessor.h"
#include "HostBuffer.h"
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
}
void KirinHyphaProcessorBase::serviceProductSignal()
{
    using namespace hypha::signal_product;
    EndpointIdentity e {};
    RunSpec request {};
    auto& h = e.host;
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
            || ! put (e.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE)) return false;
        const auto buffer = readHostBuffer (h, nativeHostContext.reaper);
        if (! buffer.valid || ! buffer.frames || buffer.generation != h.prepare) return false;
        signalMeasureCallback.observedHostAt (buffer.observedAtNs);
        h.buffer = buffer.frames;
        h.deviceIdentity = buffer.deviceIdentity;
        e.route = buffer.route; e.topology = buffer.topology;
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
        hypha::local_blind::ExactPairBinding binding;
        if (! localBlindPairBinding (binding) || ! put (request.project, juce::String (binding.projectHash))
            || ! put (request.preId, juce::String (binding.preInstanceId))) return false;
        request.pair = binding.generation;
        request.revision = productRevision;
        request.automatic = mode == 0;
        request.plan = productRevision;
        request.peakCentidB = -1800;
        auto& signalPlan = productSnapshot.signal;
        if (signalPlan.plans.empty() || signalPlan.plans.front().sampleRate != h.rate
            || signalPlan.plans.front().buffer != h.buffer
            || signalPlan.plans.front().host != juce::String::fromUTF8 (h.executable))
        {
            signalPlan.plans = { offeredPlan (h, false), offeredPlan (h, true) };
            productPlan = signalPlan.plans.front();
            signalPlan.selection = *productPlan;
            productSnapshot.automatic.revision = ++productSnapshotRevision;
        }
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
    if (valid && ! request.automatic && productPlan && signalMeasureCallback.takeResult (point))
    {
        const bool varying = point.kind == 2;
        if (point.kind && point.kind <= 3 && std::isfinite (point.value)
            && point.count == productPlan->repeats && point.plan == productPlan->plan)
        {
            auto observed = *productPlan;
            observed.origin = { point.run, point.receipt };
            observed.locked = true;
            result.run = point.run;
            result.stage = Stage::complete;
            result.points = { { observed, point.value, point.low, point.high, true, true, false, varying } };
            result.measured = 1;
            result.status = signal.status = varying
                ? juce::String (point.low, 2) + " ... " + juce::String (point.high, 2) + " dB"
                : juce::String (point.value, 2) + (point.kind == 3 ? " LU" : " dB");
            result.revision = ++productSnapshotRevision;
            return;
        }
    }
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
    productSnapshot.automatic = {};
    productPlan = plan;
    productSnapshot.signal.selection = plan;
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
    result = {};
    result.run = productRequested;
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

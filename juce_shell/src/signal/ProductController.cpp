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
        if (! e.post) return true;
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
        if (mode == 2 && productPlan)
        {
            if (! productPlan->usable() || productPlan->sampleRate != h.rate || productPlan->buffer != h.buffer)
                return false;
            request.plan = productPlan->plan;
            double peak = -120.;
            for (const auto& s : productPlan->segments)
                if (s.wave != hypha::measure_face::Wave::silence) peak = std::max (peak, s.peakDbfs);
            if (! std::isfinite (peak) || peak > 0 || peak < -60) return false;
            request.peakCentidB = static_cast<std::int16_t> (std::floor (peak * 100.));
        }
        return true;
    };
    const bool valid = observe();
    if (! valid) signalMeasureCallback.observedHostAt (0);
    signalMeasureCallback.service (valid ? e : EndpointIdentity {}, valid && e.post ? &request : nullptr);
    if (role != Role::Post) return;
    using Stage = hypha::measure_face::SessionStage;
    auto& result = productSnapshot.automatic;
    auto& signal = productSnapshot.signal;
    Status state {};
    const bool present = signalMeasureCallback.inspectCurrent (state) && state.available;
    if (! present || state.generation != productRequested) productRequested = 0;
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

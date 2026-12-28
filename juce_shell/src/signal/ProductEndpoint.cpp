#include "ProductEndpoint.h"
#include "StoppedMeasurementScope.h"
#include "ProductAdmissionDiag.h"
#include "ProductPeerDiag.h"
#include "ProductBlockMessage.h"
#if JUCE_WINDOWS
 #include <windows.h>
#elif JUCE_MAC
 #include <dlfcn.h>
#endif
namespace hypha::signal_product
{
Module::~Module()
{
    if (! handle) return;
   #if JUCE_WINDOWS
    FreeLibrary (static_cast<HMODULE> (handle));
   #elif JUCE_MAC
    dlclose (handle);
   #endif
}
namespace { std::atomic<bool> bridgeMismatch { false }; }
bool peerBridgeMismatch() noexcept { return bridgeMismatch.load(); }
bool ProductEndpoint::currentAutoItem (CurrentPostItem& out) noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! registered.post || ! requested.automatic || ! serial || invalidation.load() != lastInvalidation)
        return false;
    const auto activePost = active.borrowControl();
    return activePost && activePost->lease.serial == serial
        && readCurrentPostItem (activePost->lease, out);
   #else
    juce::ignoreUnused (out);
    return false;
   #endif
}
std::shared_ptr<Module> Module::findLoaded()
{
    auto module = std::make_shared<Module>();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    module->api = kirin_hypha_product_signal_v1();
    module->stoppedCadence = &kirin_hypha_product_stopped_observe_v2;
    module->confirmedBuffer = &kirin_hypha_product_confirmed_buffer_v1;
    module->ownClocks = &kirin_hypha_product_own_clocks_v1;
   #else
    // Resolve from our own module, never from a filename search, current
    // working directory, or the process-wide default symbol namespace.
    static const int anchor = 0;
    GetBridge get = nullptr;
   #if JUCE_MAC
    Dl_info info {};
    if (! dladdr (&anchor, &info) || ! info.dli_fname) { admission_diag::reject ("PEER_PATH"); return {}; }
    const auto own = juce::String::fromUTF8 (info.dli_fname);
   #elif JUCE_WINDOWS
    HMODULE ownHandle {};
    if (! GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
            | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR> (&anchor), &ownHandle))
        { admission_diag::reject ("PEER_PATH"); return {}; }
    wchar_t path[32768] {};
    const auto count = GetModuleFileNameW (ownHandle, path, 32768);
    if (count == 0 || count >= 32768) { admission_diag::reject ("PEER_PATH"); return {}; }
    const auto own = juce::String (path);
   #else
    const juce::String own;
   #endif
    if (! juce::File::isAbsolutePath (own) || ! own.contains ("Kirin Hypha PRE")) { admission_diag::reject ("PEER_PATH"); return {}; }
    const auto peer = own.replace ("Kirin Hypha PRE", "Kirin Hypha POST")
                         .replace ("KirinHyphaPRE_artefacts", "KirinHyphaPOST_artefacts");
    if (peer == own) { admission_diag::reject ("PEER_PATH"); return {}; }
   #if JUCE_MAC
    module->handle = dlopen (peer.toRawUTF8(), RTLD_NOLOAD | RTLD_NOW | RTLD_LOCAL | RTLD_FIRST);
    if (! module->handle) { admission_diag::reject ("PEER_MISSING"); return {}; }
    get = reinterpret_cast<GetBridge> (dlsym (module->handle, "kirin_hypha_product_signal_v1"));
    Dl_info actual {};
    if (! get || ! dladdr (reinterpret_cast<const void*> (get), &actual) || ! actual.dli_fname
        || juce::String::fromUTF8 (actual.dli_fname) != peer) { admission_diag::reject ("EXPORT"); return {}; }
    auto* end = dlsym (module->handle, "kirin_hypha_product_pre_finish_v1");
    Dl_info observed {};
    if (end && dladdr (end, &observed) && observed.dli_fbase == actual.dli_fbase)
        module->finish = reinterpret_cast<FinishPre> (end);
    auto* cadence = dlsym (module->handle, "kirin_hypha_product_stopped_observe_v2");
    Dl_info cadenceOwner {};
    if (cadence && dladdr (cadence,&cadenceOwner) && cadenceOwner.dli_fbase==actual.dli_fbase)
        module->stoppedCadence = reinterpret_cast<StoppedCadenceExchangeV2> (cadence);
    auto* confirmed = dlsym (module->handle, "kirin_hypha_product_confirmed_buffer_v1");
    Dl_info confirmedOwner {};
    if (confirmed && dladdr (confirmed, &confirmedOwner) && confirmedOwner.dli_fbase == actual.dli_fbase)
        module->confirmedBuffer = reinterpret_cast<confirmed_buffer::Exchange> (confirmed);
    auto* clocks = dlsym (module->handle, "kirin_hypha_product_own_clocks_v1");
    Dl_info clocksOwner {};
    if (clocks && dladdr (clocks, &clocksOwner) && clocksOwner.dli_fbase == actual.dli_fbase)
        module->ownClocks = reinterpret_cast<OwnPluginClocksRead> (clocks);
   #elif JUCE_WINDOWS
    HMODULE other {};
    if (! GetModuleHandleExW (0, peer.toWideCharPointer(), &other)) { admission_diag::reject ("PEER_MISSING"); return {}; }
    module->handle = other;
    module->stoppedCadence = reinterpret_cast<StoppedCadenceExchangeV2> (GetProcAddress(other,"kirin_hypha_product_stopped_observe_v2"));
    module->confirmedBuffer = reinterpret_cast<confirmed_buffer::Exchange> (
        GetProcAddress (other, "kirin_hypha_product_confirmed_buffer_v1"));
    module->ownClocks = reinterpret_cast<OwnPluginClocksRead> (
        GetProcAddress (other, "kirin_hypha_product_own_clocks_v1"));
    get = reinterpret_cast<GetBridge> (GetProcAddress (other, "kirin_hypha_product_signal_v1"));
    module->finish = reinterpret_cast<FinishPre> (GetProcAddress (other, "kirin_hypha_product_pre_finish_v1"));
   #endif
    if (! get) { admission_diag::reject ("EXPORT"); return {}; }
    module->api = get();
   #endif
    bridgeMismatch.store (module->api != nullptr && ! valid (module->api));
    if (! valid (module->api)) { admission_diag::reject ("ABI"); return {}; }
    return module;
}
ProductEndpoint::~ProductEndpoint()
{
    invalidateForNativeRelease (wait_cause::Cause::destroyed);
    clearStoppedCadence();
    forgetEndpoint();
}
std::optional<CadenceDiscoveryV2> ProductEndpoint::observeStoppedCadence(const CadenceDiscoveryV2& local,Word now)
{
    // Hold the already loaded POST only for this message-thread read/write.
    // Observing a PRE must not keep an otherwise unloaded POST resident.
    if (cadenceModuleAttempt && now>=cadenceModuleAttempt && now-cadenceModuleAttempt<20000000) return {};
    cadenceModuleAttempt=now;
    std::shared_ptr<Module> observedModule;
    try { observedModule=module?module:Module::findLoaded(); }
    catch (...) { return {}; }
    if (!observedModule || !observedModule->stoppedCadence) return {};
    CadenceDiscoveryV2 remote {};
    auto call=observedModule->stoppedCadence;
    if (local.post)
        return call(cadenceRead,0,&local,&remote,now,sizeof(local))?std::optional{remote}:std::nullopt;
    if (auto next=call(cadencePublish,cadenceToken,&local,nullptr,now,sizeof(local))) cadenceToken=next;
    return {};
}
std::uint32_t ProductEndpoint::confirmedBuffer (unsigned op, const confirmed_buffer::Request& request,
                                               Word& identity) noexcept
{
    identity = 0;
    // Like the cadence read: never keep an otherwise unloaded POST resident.
    // The pause between lookups is for the periodic read only. The user's choice
    // comes right after such a read and must never be refused by it.
    const auto now = request.now;
    if (! module && op == confirmed_buffer::opRead)
    {
        if (confirmedModuleAttempt && now >= confirmedModuleAttempt && now - confirmedModuleAttempt < 20000000) return 0;
        confirmedModuleAttempt = now;
    }
    try
    {
        const auto owner = module ? module : Module::findLoaded();
        return owner && owner->confirmedBuffer
            ? owner->confirmedBuffer (op, &request, &identity, sizeof (request)) : 0;
    }
    catch (...) { return 0; }
}
void ProductEndpoint::clearStoppedCadence() noexcept
{
    if (auto token=std::exchange(cadenceToken,0); token)
        try
        {
            if (auto observedModule=module?module:Module::findLoaded(); observedModule && observedModule->stoppedCadence)
                observedModule->stoppedCadence(cadenceForget,token,nullptr,nullptr,0,sizeof(CadenceDiscoveryV2));
        }
        catch (...) {} // absent peer or already unloading: receipt expires, never starts
}
void ProductEndpoint::forgetEndpoint() noexcept
{
    monitor.retire();
    if (serial && module) module->api->detach (serial);
    active.retire();
    serial = 0;
    stopLease = {};
    registered = {};
    choiceBound = 0;
    module.reset();
}
// Local diagnostic of why this endpoint leaves the registry and comes back as a new one.
void ProductEndpoint::noteReregister (const EndpointIdentity& id, Word rev, bool newRequest, bool transfer, bool kept) const noexcept
{
    peer_diag::Note note;
    note.reregister = true; note.post = registered.post != 0;
    note.paired = stopLease.action != 0;
    note.why = peer_diag::difference (registered, id) | (rev != lastInvalidation ? peer_diag::invalidation : 0u)
             | (newRequest ? peer_diag::request : 0u) | (transfer ? peer_diag::transfer : 0u);
    note.why |= nativeReleases.load() != lastNativeReleases ? peer_diag::released : 0u;
    note.framesWas = registered.host.frames; note.framesNow = id.host.frames; note.kept = kept;
    peer_diag::book.add (note);
}
void ProductEndpoint::service (const EndpointIdentity& id, const RunSpec* spec)
{
    withdrawReplacedChoice();
    admission_diag::appendWaitCauses();
    // No publication after this service: no next take will follow.
    const struct Settle
    {
        ProductEndpoint& e;
        ~Settle() { if (! e.active.control()) kirin_hypha_post_hold_end_bridge (e.hold.get()); }
    } settle { *this };
    if (! countsApart && (sonarDeviceBufferNotice (id.host.wrapper, id.host.executable)
                          || (id.host.wrapper == 1 && studioDeviceBufferNotice (1, id.host.executable))))
        separateClocks.store (countsApart = true, std::memory_order_relaxed);
    const Word rev = invalidation.load(), releases = nativeReleases.load();
    const bool passivePost = ! spec && monitorOnly (id);
    const bool eligible = observed (id.host) || passivePost;
    // One click hands the old protection over once; the next service is ordinary.
    const bool transfer = nextPressTransfer.exchange (false, std::memory_order_acq_rel);
    const bool newRequest = (id.post && id.route != 2 && (spec ? (requested.pair != spec->pair || requested.plan != spec->plan
            || requested.revision != spec->revision || requested.automatic != spec->automatic
            || requested.program.id != spec->program.id || requested.program.seed != spec->program.seed
            || requested.program.hz != spec->program.hz || requested.program.peak != spec->program.peak
            || requested.program.frames != spec->program.frames || requested.program.repeats != spec->program.repeats
            || requested.program.digest != spec->program.digest
            || requested.program.wave != spec->program.wave || requested.program.purpose != spec->program.purpose
            || requested.peakCentidB != spec->peakCentidB || std::strcmp (requested.preId, spec->preId)
            || std::strcmp (requested.project, spec->project)) : requested.pair != 0));
    const bool changed = transfer || rev != lastInvalidation || ! eligible
        || ! sameHost (id.host, registered.host) || id.host.prepare != registered.host.prepare
        || id.host.clockEpoch != registered.host.clockEpoch || std::strcmp (id.project, registered.project)
        || id.route != registered.route || id.topology != registered.topology || id.wired != registered.wired
        || std::strcmp (id.instance, registered.instance) || id.post != registered.post
        || newRequest;
    const auto changeCause = rev != lastInvalidation ? wait_cause::Cause::passiveUnstable
        : observed (id.host) && sameHost (id.host, registered.host) ? wait_cause::Cause::requestChanged
        : wait_cause::Cause::hostChanged;
    if (changed && stopLease.action && module)
    {
        noteEnd (stopLease.action, changeCause);
        module->api->revoke (&stopLease);
    }
    if (module)
    {
        if (serial) module->api->observeHost (serial, changed ? 0 : hostEvidenceAt.load());
        module->api->collectRetired();
        separateClocks.store (countsApart || (module->ownClocks && module->ownClocks() != 0), std::memory_order_relaxed);
    }
    if (auto* current = active.control())
    {
        if (changed)
        {
            wait_cause::endpointLatch.note (changeCause);
            noteEnd (current->lease.action, changeCause);
            current->module->api->revoke (&current->lease);
        }
        if (transfer && registered.post && ownsPostOutput())
        {
            // The Rust hold already contains this run's interval; it stays
            // muted there without the old slot, until its proof or the press.
            kirin_hypha_post_hold_end_bridge (hold.get());
            noteReregister (id, rev, newRequest, transfer, false);
            forgetEndpoint();
            return; // never prepare/start another run on the same click
        }
        Status state {};
        // Keep the old POST lease solely for a fenced drain. Registering the
        // new format first would discard the only owner of the muted output.
        if (status (state)) return;
        // A transient status loss is not a release decision: while the old
        // command itself still mutes, its lease remains addressable. What only
        // the hold keeps muted needs no lease, and may await the next one.
        if (registered.post && commandOutput.load()) return;
        active.retire();
    }
    if (changed && serial)
    {
        // Only the callback size changed: keep this registration, so a run that watches this
        // Hypha goes on watching it. The registry checks the same thing and may refuse.
        const bool kept = module && ! transfer && ! newRequest && eligible && releases == lastNativeReleases
            && onlyCallbackSizeChanged (registered, id) && module->api->reobserve (serial, &id) != 0;
        noteReregister (id, rev, newRequest, transfer, kept);
        if (kept)
        {
            registered = id;
            stopLease = {};
            module->api->observeHost (serial, hostEvidenceAt.load());
        }
        else forgetEndpoint();
    }
    lastInvalidation = rev;
    lastNativeReleases = releases;
    if (! eligible || ! active.collect())
    { admission_diag::reject ("ENDPOINT_OBSERVATION"); return; }
    if (! module) module = Module::findLoaded();
    if (! module) return;
    auto* api = module->api;
    if (! serial)
    {
        serial = api->registerEndpoint (&id);
        if (! serial) { admission_diag::reject ("ENDPOINT"); module.reset(); return; }
        const auto index = api->witnessIndex (serial);
        if (index == UINT32_MAX || ! monitor.publish (
            std::make_unique<Publication> (Publication { module, { serial, 0, index } })))
        { admission_diag::reject ("ENDPOINT_PUBLICATION"); forgetEndpoint(); return; }
        registered = id;
        api->observeHost (serial, hostEvidenceAt.load());
        std::uint32_t confirmedSize {};
        const auto choice = currentChoice (confirmedSize);
        // A busy book must not leave this endpoint without the check.
        choiceBound = choice == id.host.deviceIdentity ? choice
                    : confirmed_buffer::relied (id.host, id.host);
        requested = spec ? *spec : RunSpec {};
    }
    if (id.route == 2 || (id.post && !spec)) return; // register a witness, never arm the master
    EndpointLease l {};
    if (! api->acquireTrial (serial, &l))
    {
        if (! id.post || ! spec || ! api->preparePair (serial, spec)
            || ! api->acquireTrial (serial, &l))
        { admission_diag::reject (id.post ? "PAIR_LEASE" : "PRE_NOT_ASSIGNED"); return; }
    }
    if (l.serial != serial || ! l.run || rev != invalidation.load()
        || ! active.publish (std::make_unique<Publication> (Publication { module, l }))
        || ! api->publish (&l) || invalidation.load() != rev)
    {
        admission_diag::reject ("PUBLISH");
        api->revoke (&l);
        active.retire();
    }
    else stopLease = l;
}
bool ProductEndpoint::status (Status& state, std::uint32_t op, Word gen, Word seq) noexcept
{
    auto p = active.borrowControl();
    // A sound starts only on evidence read within the short grace, stall or not.
    if (op == press && evidenceExpired (live_compare::callbackWallNanos(), hostEvidenceAt.load())) return false;
    if (p) return p->module->api->control (&p->lease, op, gen, seq, &state);
    return op == stop && module && gen != 0 && stopLease.action == gen && serial == stopLease.serial
        && module->api->control (&stopLease, stop, gen, 0, &state);
}
Word ProductEndpoint::currentUserGeneration() noexcept
{
    Status s {};
    if (! registered.post) return 0;
    if (status (s) && s.available) return s.generation;
    // During handoff the old publication may be gone; keep Stop addressable.
    // This fallback is not a start authorization (controlReady remains false).
    auto p = active.borrowControl();
    return p ? p->lease.action : stopLease.action;
}
bool ProductEndpoint::controlReady() noexcept
{
    if (withdrawReplacedChoice()) return false;
    Status s {};
    return status (s) && s.ready;
}
signal_measure::NativeCallback::PreReadout ProductEndpoint::preReadout (Word) noexcept
{
    Status s {};
    if (! registered.post && status (s) && s.reportStamp) return { s.generation, s.peak };
    return {};
}
bool ProductEndpoint::stopFromPre (Word generation) noexcept
{
    Status s {};
    return ! registered.post && generation && status (s, stop, generation);
}
bool ProductEndpoint::userAction (Native::UserAction action, Word sequence) noexcept
{
    if (action == Native::UserAction::releaseQuietTail) return releaseOutput();
    // Stop must still reach the old run; only a start is refused.
    if (withdrawReplacedChoice() && action == Native::UserAction::start) return false;
    const auto gen = currentUserGeneration();
    if (! gen) return false;
    Status state {};
    const auto op = action == Native::UserAction::start ? press : stop;
    const bool accepted = status (state, op, gen, sequence);
    if (accepted) stoppedByUser = op == stop;
    return accepted;
}
bool ProductEndpoint::releaseOutput() noexcept
{
    withdrawReplacedChoice();
    // Noted first: a take that begins after this look is not what the user means.
    kirin_hypha_post_hold_note_seen (hold.get());
    // Never while a take is live and its PRE has not stopped: that needs Stop first.
    Status s {};
    if (stopComesFirst())
    {
        const auto gen = currentUserGeneration();
        if (! gen || ! status (s, releaseTail, gen)) return false;
    }
    // The hold alone decides: it ends the command, too, at the next block.
    return kirin_hypha_post_hold_release (hold.get()) != 0;
}
}

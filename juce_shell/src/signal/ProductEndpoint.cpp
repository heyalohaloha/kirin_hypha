#include "ProductEndpoint.h"
#include "ProductAdmissionDiag.h"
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
std::shared_ptr<Module> Module::findLoaded()
{
    auto module = std::make_shared<Module>();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    module->api = kirin_hypha_product_signal_v1();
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
   #elif JUCE_WINDOWS
    HMODULE other {};
    if (! GetModuleHandleExW (0, peer.toWideCharPointer(), &other)) { admission_diag::reject ("PEER_MISSING"); return {}; }
    module->handle = other;
    get = reinterpret_cast<GetBridge> (GetProcAddress (other, "kirin_hypha_product_signal_v1"));
    module->finish = reinterpret_cast<FinishPre> (GetProcAddress (other, "kirin_hypha_product_pre_finish_v1"));
   #endif
    if (! get) { admission_diag::reject ("EXPORT"); return {}; }
    module->api = get();
   #endif
    if (! valid (module->api)) { admission_diag::reject ("ABI"); return {}; }
    return module;
}
ProductEndpoint::~ProductEndpoint()
{
    invalidateForNativeRelease();
    forgetEndpoint();
}
void ProductEndpoint::forgetEndpoint() noexcept
{
    monitor.retire();
    if (serial && module) module->api->detach (serial);
    active.retire();
    serial = 0;
    stopLease = {};
    registered = {};
    module.reset();
}
void ProductEndpoint::service (const EndpointIdentity& id, const RunSpec* spec)
{
    if (module) module->api->collectRetired();
    const Word rev = invalidation.load();
    const bool changed = rev != lastInvalidation || ! observed (id.host)
        || ! sameHost (id.host, registered.host) || id.host.prepare != registered.host.prepare
        || id.host.clockEpoch != registered.host.clockEpoch || std::strcmp (id.project, registered.project)
        || id.route != registered.route || id.topology != registered.topology
        || std::strcmp (id.instance, registered.instance) || id.post != registered.post
        || (id.post && id.route != 2 && (! spec || requested.pair != spec->pair || requested.plan != spec->plan
            || requested.revision != spec->revision || requested.automatic != spec->automatic
            || requested.program.id != spec->program.id || requested.program.seed != spec->program.seed
            || requested.program.hz != spec->program.hz || requested.program.peak != spec->program.peak
            || requested.program.frames != spec->program.frames || requested.program.repeats != spec->program.repeats
            || requested.program.digest != spec->program.digest
            || requested.program.wave != spec->program.wave || requested.program.purpose != spec->program.purpose
            || requested.peakCentidB != spec->peakCentidB || std::strcmp (requested.preId, spec->preId)
            || std::strcmp (requested.project, spec->project)));
    if (changed && stopLease.action && module) module->api->revoke (&stopLease);
    if (auto* current = active.control())
    {
        if (changed) current->module->api->revoke (&current->lease);
        Status state {};
        // Keep the old POST lease solely for a fenced drain. Registering the
        // new format first would discard the only owner of the muted output.
        if (status (state)) return;
        active.retire();
    }
    if (changed && serial) forgetEndpoint();
    lastInvalidation = rev;
    if (! observed (id.host) || (id.post && id.route != 2 && ! spec) || ! active.collect())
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
        if (spec) requested = *spec;
    }
    if (id.route == 2) return; // register a witness, never arm the master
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
    Status s {};
    return status (s) && s.ready;
}
signal_measure::NativeCallback::PreReadout ProductEndpoint::preReadout (Word) noexcept
{
    Status s {};
    if (! registered.post && status (s) && s.reportStamp) return { s.generation, s.peak };
    return {};
}
void ProductEndpoint::stopFromPre (Word generation) noexcept
{
    Status s {};
    if (! registered.post) status (s, stop, generation);
}
bool ProductEndpoint::userAction (Native::UserAction action, Word sequence) noexcept
{
    const auto gen = currentUserGeneration();
    if (! gen) return false;
    Status state {};
    const auto op = action == Native::UserAction::start ? press
                  : action == Native::UserAction::stop ? stop : releaseTail;
    return status (state, op, gen, sequence);
}
}

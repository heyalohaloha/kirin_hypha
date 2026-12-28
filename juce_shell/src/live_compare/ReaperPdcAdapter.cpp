#include "ReaperPdcAdapter.h"
#include "ReaperReportedRate.h"
#include "ReaperStoppedTopology.h"
#include "ReaperDirectSend.h"
#include "ReaperSoleWayOut.h"
#include "ReaperChainReader.h"
#include "CallbackWallClock.h"
#include <pluginterfaces/base/funknown.h>
#include <juce_events/juce_events.h>
#include <mutex>
#include <cstring>
#if defined (_WIN32)
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace hypha::live_compare
{
namespace
{
// Public IReaperHostApplication ABI, REAPER SDK sdk/reaper_vst3_interfaces.h.
// Selector 6 is NOT a VST3 slot index. No fxdsp private structure is dereferenced.
class ReaperHost : public Steinberg::FUnknown
{
public:
    virtual void* PLUGIN_API getReaperApi (const char*) = 0;
    virtual void* PLUGIN_API getReaperParent (Steinberg::uint32) = 0;
    virtual void* PLUGIN_API reaperExtended (Steinberg::uint32, void*, void*, void*) = 0;
};
constexpr Steinberg::TUID reaperHostId = INLINE_UID (0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);
template <typename T> void resolve (ReaperHost& host, T& target, const char* name)
{ target = reinterpret_cast<T> (host.getReaperApi (name)); }
std::uint64_t processId() noexcept
{
   #if defined (_WIN32)
    return static_cast<std::uint64_t> (GetCurrentProcessId());
   #else
    return static_cast<std::uint64_t> (getpid());
   #endif
}
}
struct ReaperPdcAdapter::Impl
{
    std::mutex mutex; // non-RT setHost/service only
    Steinberg::FUnknown* host = nullptr;
    ReaperHost* transportHost = nullptr; // held while the audio thread may ask for the parent
    // The chain answer of one project revision: saved states are not read again until it moves.
    ReaperSoleWayCache chain;
    ~Impl()
    {
        if (transportHost) transportHost->release();
        if (host) host->release();
    }
};
ReaperPdcAdapter::ReaperPdcAdapter() : impl (std::make_unique<Impl>()) {}
ReaperPdcAdapter::~ReaperPdcAdapter() = default;
void ReaperPdcAdapter::setHost (Steinberg::FUnknown* host)
{
    std::lock_guard<std::mutex> lock (impl->mutex);
    mailbox.invalidate();
    transportWitness.unbind();
    impl->chain = {};
    if (impl->transportHost) impl->transportHost->release();
    impl->transportHost = nullptr;
    if (host) host->addRef();
    if (impl->host) impl->host->release();
    impl->host = host;
}
bool ReaperPdcAdapter::serviceTransport()
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (!manager || !manager->isThisTheMessageThread()) return false;
    std::lock_guard<std::mutex> lock (impl->mutex);
    // Before the reads: a reprepare during them leaves this binding unusable.
    const auto generation = transportWitness.generation();
    void* raw = nullptr;
    if (!impl->transportHost && impl->host
        && impl->host->queryInterface (reaperHostId, &raw) == Steinberg::kResultOk && raw)
        impl->transportHost = static_cast<ReaperHost*> (raw);
    auto* host = impl->transportHost;
    if (!host) { transportWitness.unbind(); return false; }
    bool (*valid) (void*, void*, const char*) = nullptr;
    ReaperTransportSource source;
    resolve (*host, valid, "ValidatePtr2");
    resolve (*host, source.playState, "GetPlayStateEx");
    source.host = host;
    source.parentProject = [] (void* context) { return static_cast<ReaperHost*> (context)->getReaperParent (3); };
    // This FX's own project every time, never REAPER's current tab or a remembered pointer.
    auto* project = host->getReaperParent (3);
    if (!valid || !source.playState || !project || !valid (project, project, "ReaProject*"))
        transportWitness.unbind();
    else
        transportWitness.bind (source, project, generation);
    return transportWanted.load (std::memory_order_relaxed);
}
bool ReaperPdcAdapter::readStoppedDevice (std::uint32_t rate, std::uint32_t& frames,
                                                std::uint64_t& identity,
                                                std::uint8_t& route, std::uint64_t& topology) const
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (!manager || !manager->isThisTheMessageThread()) return false;
    std::lock_guard<std::mutex> lock (impl->mutex);
    void* raw = nullptr;
    if (!impl->host || impl->host->queryInterface (reaperHostId, &raw) != Steinberg::kResultOk || !raw)
        return false;
    auto* host = static_cast<ReaperHost*> (raw);
    struct Release { ReaperHost* host; ~Release() { host->release(); } } release { host };
    bool (*device) (const char*, char*, int) = nullptr;
    resolve (*host, device, "GetAudioDeviceInfo");
    if (! device) return false;
    const auto read = [&] (const char* key, bool* answered = nullptr) {
        char data[1024] {};
        const bool ok = device (key, data, 1024) && data[1023] == 0 && std::strlen (data) < 1023;
        if (answered) *answered = ok;
        return ok ? juce::String::fromUTF8 (data) : juce::String();
    };
    bool modeAnswered = false;
    const auto size = read ("BSIZE"), sampleRate = read ("SRATE");
    const auto output = read ("IDENT_OUT"), mode = read ("MODE", &modeAnswered);
    const auto sameMode = [&] { bool ok = false; return mode == read ("MODE", &ok) && ok; };
   #if JUCE_WINDOWS
    constexpr bool windows = true;
   #else
    constexpr bool windows = false;
   #endif
    if (size.isEmpty() || size.length() > 4 || ! size.containsOnly ("0123456789")
        || size.getIntValue() <= 0 || size.getIntValue() > 4096
        || ! reaperRateEquals (sampleRate.toRawUTF8(), rate)
        || ! reaperDeviceNamed (modeAnswered, mode.toRawUTF8(), output.toRawUTF8(), windows)
        || output != read ("IDENT_OUT") || ! sameMode()
        || size != read ("BSIZE") || sampleRate != read ("SRATE")) return false;
    std::uint8_t checkedRoute = 0;
    std::uint64_t checkedTopology = 0;
    int checkedRevision = -1;
    void* (*masterTrack) (void*) = nullptr;
    void* (*parentTrack) (void*) = nullptr;
    resolve (*host, parentTrack, "GetParentTrack");
    ReaperChainApi api;
    resolve (*host, api.valid, "ValidatePtr2");
    resolve (*host, api.changes, "GetProjectStateChangeCount");
    resolve (*host, api.trackInfo, "GetMediaTrackInfo_Value");
    resolve (*host, masterTrack, "GetMasterTrack");
    auto* project = host->getReaperParent (3);
    auto* track = host->getReaperParent (1);
    auto* take = host->getReaperParent (2);
    if (project && track && ! take && masterTrack && api.valid
        && api.changes && api.trackInfo && api.valid (project, project, "ReaProject*")
        && api.valid (project, track, "MediaTrack*"))
    {
        const auto revision = api.changes (project);
        const auto* main = masterTrack (project);
        if (main && revision >= 0 && api.trackInfo (track, "B_MUTE") == 0
            && api.trackInfo (track, "D_VOL") > 0 && api.trackInfo (track, "I_NCHAN") == 2)
        {
            if (track == main) checkedRoute = 2;
            else if (reaperDirectMainSend (parentTrack != nullptr, parentTrack && parentTrack (track) != nullptr,
                        api.trackInfo (track, "B_MAINSEND"), api.trackInfo (track, "I_FOLDERDEPTH"))) checkedRoute = 1;
            if (api.changes (project) != revision || host->getReaperParent (3) != project
                || host->getReaperParent (1) != track) return false;
            // REAPER's revision starts independently for every open project.
            // A quiet master from another tab is not this track's downstream
            // witness even when both projects have the same revision.
            checkedRevision = revision;
            checkedTopology = reaperStoppedTopology (reinterpret_cast<std::uintptr_t> (project), revision);
        }
    }
    // Read the device again after the topology lookup. Neither a tab change
    // nor an engine change may pair an old device observation with a new route.
    if (output != read ("IDENT_OUT") || ! sameMode() || size != read ("BSIZE")
        || sampleRate != read ("SRATE") || host->getReaperParent (3) != project
        || host->getReaperParent (1) != track || host->getReaperParent (2) != take)
        return false;
    if (checkedTopology != 0)
    {
        if (checkedRoute == 1 && (! parentTrack || parentTrack (track) != nullptr)) return false;
        const auto revision = api.changes (project);
        if (revision != checkedRevision)
            return false;
    }
    const auto checkedIdentity = static_cast<std::uint64_t> ((mode + ":" + output).hashCode64());
    if (! checkedIdentity) return false;
    frames = static_cast<std::uint32_t> (size.getIntValue());
    identity = checkedIdentity;
    route = checkedRoute;
    topology = checkedTopology;
    return true;
}
bool ReaperPdcAdapter::soleWayOut (const juce::String& preId, std::uint64_t topology, std::uint64_t preparation, std::uint64_t pair) const
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (preId.isEmpty() || topology == 0 || ! manager || ! manager->isThisTheMessageThread()) return false;
    std::lock_guard<std::mutex> lock (impl->mutex);
    void* raw = nullptr;
    if (! impl->host || impl->host->queryInterface (reaperHostId, &raw) != Steinberg::kResultOk || ! raw)
        return false;
    auto* host = static_cast<ReaperHost*> (raw);
    struct Release { ReaperHost* host; ~Release() { host->release(); } } release { host };
    bool (*valid) (void*, void*, const char*) = nullptr;
    ReaperSoleWayApi api;
    resolve (*host, valid, "ValidatePtr2");
    resolve (*host, api.changes, "GetProjectStateChangeCount");
    resolve (*host, api.trackInfo, "GetMediaTrackInfo_Value");
    resolve (*host, api.sends, "GetTrackNumSends");
    resolve (*host, api.count, "TrackFX_GetCount");
    resolve (*host, api.named, "TrackFX_GetNamedConfigParm");
    auto* project = host->getReaperParent (3);
    auto* track = host->getReaperParent (1);
    if (! project || ! track || host->getReaperParent (2) || ! valid || ! api.changes
        || ! valid (project, project, "ReaProject*") || ! valid (project, track, "MediaTrack*")) return false;
    const auto revision = api.changes (project);
    // The same revision the route was read at, or the answers would belong to two wirings.
    if (revision < 0 || reaperStoppedTopology (reinterpret_cast<std::uintptr_t> (project), revision) != topology)
        return false;
    return impl->chain.check (api, track, preId, topology, preparation, pair, [&]
    {
        return api.changes (project) == revision && host->getReaperParent (3) == project
            && host->getReaperParent (1) == track && ! host->getReaperParent (2);
    });
}
void ReaperPdcAdapter::service (bool interested, bool returnOnly)
{
    inspecting = false;
    if (!needsService()) return;
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (!manager || !manager->isThisTheMessageThread()) return;
    std::lock_guard<std::mutex> lock (impl->mutex);
    ReaperCallbackWitness before, after;
    ReaperPdcObservation reading;
    bool playing = false, exactW5Read = false;
    mailbox.witness (before);
    inspecting = reaperMonitorRequired (needsService(), interested, before.playing);
    if (!inspecting) return;
    ReaperChainRestriction reason = ReaperChainRestriction::unavailable;
    void* raw = nullptr;
    if (impl->host && impl->host->queryInterface (reaperHostId, &raw) == Steinberg::kResultOk && raw)
    {
        auto* host = static_cast<ReaperHost*> (raw);
        ReaperChainApi api;
        resolve (*host, api.valid, "ValidatePtr2"); resolve (*host, api.count, "TrackFX_GetCount");
        resolve (*host, api.inputCount, "TrackFX_GetRecCount");
        resolve (*host, api.named, "TrackFX_GetNamedConfigParm"); resolve (*host, api.fxGuid, "TrackFX_GetFXGUID");
        resolve (*host, api.trackGuid, "GetTrackGUID"); resolve (*host, api.enabled, "TrackFX_GetEnabled");
        resolve (*host, api.offline, "TrackFX_GetOffline"); resolve (*host, api.playing, "GetPlayStateEx");
        resolve (*host, api.changes, "GetProjectStateChangeCount");
        resolve (*host, api.trackInfo, "GetMediaTrackInfo_Value"); resolve (*host, api.playRate, "Master_GetPlayRate");
        auto* project = host->getReaperParent (3);
        auto* track = host->getReaperParent (1);
        auto* take = host->getReaperParent (2);
        // Same process API address plus PID distinguishes process incarnations in these opaque
        // fingerprints. PRE owner/generation separately prevents any old mapping from re-entry.
        const auto process = processId()
            ^ static_cast<std::uint64_t> (reinterpret_cast<std::uintptr_t> (api.named));
        const auto first = readReaperChain (api, project, track, take, process, nullptr, returnOnly);
        const auto second = readReaperChain (api, project, track, take, process, &reason, returnOnly);
        if (first.sameLayout (second) && project == host->getReaperParent (3)
            && track == host->getReaperParent (1) && take == host->getReaperParent (2))
        { reading = second; playing = true; exactW5Read = first.sameStrict (second); }
        host->release();
    }
    limitation.store (reason);
    mailbox.witness (after);
    mailbox.publish (reading, before, after, playing, callbackWallNanos(), exactW5Read && !returnOnly);
}
std::vector<ReaperCandidateName> ReaperPdcAdapter::candidateNames() const
{
    std::vector<ReaperCandidateName> result;
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (!manager || !manager->isThisTheMessageThread()) return result;
    std::lock_guard<std::mutex> lock (impl->mutex);
    void* raw = nullptr;
    if (!impl->host || impl->host->queryInterface (reaperHostId, &raw) != Steinberg::kResultOk || !raw) return result;
    auto* host = static_cast<ReaperHost*> (raw);
    ReaperChainApi api;
    resolve (*host, api.valid, "ValidatePtr2"); resolve (*host, api.count, "TrackFX_GetCount");
    resolve (*host, api.named, "TrackFX_GetNamedConfigParm"); resolve (*host, api.changes, "GetProjectStateChangeCount");
    auto* project = host->getReaperParent (3); auto* track = host->getReaperParent (1);
    if (project && track && !host->getReaperParent (2) && api.valid && api.count && api.named && api.changes
        && api.valid (project, project, "ReaProject*") && api.valid (project, track, "MediaTrack*"))
    {
        const auto revision = api.changes (project), count = api.count (track);
        std::vector<char> buffer (262144, 0);
        const auto read = [&] (int slot, const char* key) -> juce::String
        {
            std::fill (buffer.begin(), buffer.end(), '\x7f');
            if (!api.named (track, slot, key, buffer.data(), static_cast<int> (buffer.size()))) return {};
            const auto end = std::find (buffer.begin(), buffer.end(), '\0');
            if (end == buffer.end() || end + 1 == buffer.end()) return {};
            return juce::String::fromUTF8 (buffer.data(), static_cast<int> (end - buffer.begin()));
        };
        if (count >= 0 && count <= 256)
            for (int slot = 0; slot < count; ++slot)
            {
                if (read (slot, "fx_type") != "VST3" || !reaperIdentityNamesClass (
                    read (slot, "fx_ident").toStdString(), "4B6972696E4879706861505245763031")) continue;
                if (read (slot, "parent_container").isNotEmpty()) continue;
                const auto id = candidateIdentityFromChunk (read (slot, "vst_chunk"));
                if (id.isNotEmpty()) result.push_back ({ id, read (slot, "renamed_name"), slot });
            }
        if (api.count (track) != count || api.changes (project) != revision
            || host->getReaperParent (3) != project || host->getReaperParent (1) != track) result.clear();
    }
    host->release();
    return result;
}

AutomaticPairTrack ReaperPdcAdapter::automaticPairTrackFor (const juce::String& instanceId) const
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (instanceId.isEmpty() || !manager || !manager->isThisTheMessageThread())
        return AutomaticPairTrack::unknown;
    std::lock_guard<std::mutex> lock (impl->mutex);
    void* raw = nullptr;
    if (!impl->host || impl->host->queryInterface (reaperHostId, &raw) != Steinberg::kResultOk || !raw)
        return AutomaticPairTrack::unknown;
    auto* host = static_cast<ReaperHost*> (raw);
    const auto inspect = [&] {
        ReaperChainApi api;
        int (*trackCount) (void*) = nullptr;
        void* (*getTrack) (void*, int) = nullptr;
        void* (*masterTrack) (void*) = nullptr;
        resolve (*host, api.valid, "ValidatePtr2"); resolve (*host, api.count, "TrackFX_GetCount");
        resolve (*host, api.named, "TrackFX_GetNamedConfigParm"); resolve (*host, api.changes, "GetProjectStateChangeCount");
        resolve (*host, trackCount, "CountTracks"); resolve (*host, getTrack, "GetTrack");
        resolve (*host, masterTrack, "GetMasterTrack");
        auto* project = host->getReaperParent (3);
        auto* track = host->getReaperParent (1);
        if (!project || !track || host->getReaperParent (2) || !api.valid || !api.count || !api.named
            || !api.changes || !trackCount || !getTrack || !masterTrack
            || !api.valid (project, project, "ReaProject*") || !api.valid (project, track, "MediaTrack*"))
            return AutomaticPairTrack::unknown;
        const auto revision = api.changes (project), tracks = trackCount (project);
        if (tracks < 0 || tracks > 64) return AutomaticPairTrack::unknown;
        int own = 0, other = 0, slotsBudget = 256, chunkBudget = 12;
        bool complete = true, foundOwnTrack = false;
        std::vector<char> buffer (262144);
        const auto read = [&] (void* expectedTrack, int slot, const char* key, bool chunk = false) {
            const auto endBuffer = buffer.begin() + (chunk ? buffer.size() : 1024u);
            std::fill (buffer.begin(), endBuffer, '\x7f');
            if (!api.named (expectedTrack, slot, key, buffer.data(), static_cast<int> (endBuffer - buffer.begin())))
                return juce::String();
            const auto end = std::find (buffer.begin(), endBuffer, '\0');
            return end == endBuffer || end + 1 == endBuffer ? juce::String()
                : juce::String::fromUTF8 (buffer.data(), static_cast<int> (end - buffer.begin()));
        };
        for (int t = -1; t < tracks && complete; ++t)
        {
            auto* candidateTrack = t < 0 ? masterTrack (project) : getTrack (project, t);
            if (!candidateTrack || !api.valid (project, candidateTrack, "MediaTrack*")) { complete = false; break; }
            const auto slots = api.count (candidateTrack);
            if (slots < 0 || slots > slotsBudget) { complete = false; break; }
            slotsBudget -= slots;
            foundOwnTrack |= candidateTrack == track;
            for (int i = 0; i < slots && complete; ++i)
            {
                const auto type = read (candidateTrack, i, "fx_type");
                if (type.isEmpty() || type == "Container") { complete = false; break; }
                if (type != "VST3") continue;
                const auto identity = read (candidateTrack, i, "fx_ident");
                if (identity.isEmpty()) { complete = false; break; }
                if (!reaperIdentityNamesClass (identity.toStdString(), "4B6972696E4879706861505245763031"))
                    continue;
                if (chunkBudget-- <= 0) { complete = false; break; }
                const auto id = candidateIdentityFromChunk (read (candidateTrack, i, "vst_chunk", true));
                if (id.isEmpty()) { complete = false; break; }
                if (id == instanceId) ++(candidateTrack == track ? own : other);
            }
        }
        const auto still = host->getReaperParent (3) == project && host->getReaperParent (1) == track
            && !host->getReaperParent (2) && api.valid (project, project, "ReaProject*")
            && trackCount (project) == tracks && api.changes (project) == revision;
        return automaticPairTrack (own, other, still, complete && foundOwnTrack);
    };
    const auto result = inspect();
    host->release();
    return result;
}

}

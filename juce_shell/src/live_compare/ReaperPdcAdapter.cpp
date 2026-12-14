#include "ReaperPdcAdapter.h"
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
    ~Impl() { if (host) host->release(); }
};
ReaperPdcAdapter::ReaperPdcAdapter() : impl (std::make_unique<Impl>()) {}
ReaperPdcAdapter::~ReaperPdcAdapter() = default;
void ReaperPdcAdapter::setHost (Steinberg::FUnknown* host)
{
    std::lock_guard<std::mutex> lock (impl->mutex);
    mailbox.invalidate();
    if (host) host->addRef();
    if (impl->host) impl->host->release();
    impl->host = host;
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
    const auto read = [&] (const char* key) {
        char data[1024] {};
        if (!device (key, data, 1024) || data[1023] != 0 || std::strlen (data) >= 1023) return juce::String();
        return juce::String::fromUTF8 (data);
    };
    const auto size = read ("BSIZE"), sampleRate = read ("SRATE");
    const auto output = read ("IDENT_OUT"), mode = read ("MODE");
    if (size.isEmpty() || size.length() > 4 || ! size.containsOnly ("0123456789")
        || size.getIntValue() <= 0 || size.getIntValue() > 4096
        || sampleRate.isEmpty() || ! sampleRate.containsOnly ("0123456789.")
        || sampleRate.getDoubleValue() != static_cast<double> (rate) || output.isEmpty() || mode.isEmpty()
        || output != read ("IDENT_OUT") || mode != read ("MODE")
        || size != read ("BSIZE") || sampleRate != read ("SRATE")) return false;
    route = 0;
    topology = 0;
    void* (*masterTrack) (void*) = nullptr;
    ReaperChainApi api;
    resolve (*host, api.valid, "ValidatePtr2");
    resolve (*host, api.changes, "GetProjectStateChangeCount");
    resolve (*host, api.trackInfo, "GetMediaTrackInfo_Value");
    resolve (*host, masterTrack, "GetMasterTrack");
    auto* project = host->getReaperParent (3);
    auto* track = host->getReaperParent (1);
    if (project && track && ! host->getReaperParent (2) && masterTrack && api.valid
        && api.changes && api.trackInfo && api.valid (project, project, "ReaProject*")
        && api.valid (project, track, "MediaTrack*"))
    {
        const auto revision = api.changes (project);
        const auto* main = masterTrack (project);
        if (main && revision >= 0 && api.trackInfo (track, "B_MUTE") == 0
            && api.trackInfo (track, "D_VOL") > 0 && api.trackInfo (track, "I_NCHAN") == 2)
        {
            if (track == main) route = 2;
            else if (api.trackInfo (track, "B_MAINSEND") == 1
                  && api.trackInfo (track, "I_FOLDERDEPTH") == 0) route = 1;
            if (api.changes (project) != revision || host->getReaperParent (3) != project
                || host->getReaperParent (1) != track) return false;
            topology = static_cast<std::uint64_t> (revision) + 1;
        }
    }
    frames = static_cast<std::uint32_t> (size.getIntValue());
    identity = static_cast<std::uint64_t> ((mode + ":" + output).hashCode64());
    return identity != 0;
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

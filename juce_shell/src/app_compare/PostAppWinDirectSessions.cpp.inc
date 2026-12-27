// Windows implementation fragment, included only from the owning .cpp file(s).
#pragma once
// Private fragment of PostAppWinCapture.cpp; uses its same-user process admission.
namespace direct
{
using namespace win_direct;
using Key = std::pair<juce::String, juce::String>; // render endpoint + session INSTANCE
using Time = std::uint64_t;

struct Reading
{
    float level {};
    BOOL mute {};
    bool valid() const noexcept { return level >= 0.f && level <= 1.f; }
};
struct Record
{
    Key key;
    Process root, leaf;
    Reading before;
    Time written {}, ended {}; // FILETIME: when lowered, and when that process ended (0: unknown)
    bool hold {};              // another record of this app was restored
};
struct Target
{
    Process leaf;
    ComPtr<IMMDevice> endpoint;
    ComPtr<IAudioSessionControl2> control;
    ComPtr<ISimpleAudioVolume> volume;
    bool read (Reading& value) const noexcept
    {
        return volume->GetMasterVolume (&value.level) == S_OK
            && volume->GetMute (&value.mute) == S_OK && value.valid();
    }
    bool matches (const Key& key, bool requireActive) const
    {
        AudioSessionState state {};
        DWORD pid {};
        if (control->GetState (&state) != S_OK || state == AudioSessionStateExpired
            || (requireActive && state != AudioSessionStateActive)
            || control->IsSystemSoundsSession() != S_FALSE
            || ! namesOwner (control->GetProcessId (&pid)) || pid != leaf.pid
            || ! leaf.same ({ pid, appBirth (pid) })) return false;
        LPWSTR device {};
        const auto deviceOk = endpoint && endpoint->GetId (&device) == S_OK;
        std::unique_ptr<wchar_t, decltype (&CoTaskMemFree)> releaseDevice (device, CoTaskMemFree);
        if (! deviceOk || ! device || key.first != juce::String (device)) return false;
        LPWSTR id {};
        const auto ok = control->GetSessionInstanceIdentifier (&id) == S_OK;
        std::unique_ptr<wchar_t, decltype (&CoTaskMemFree)> release (id, CoTaskMemFree);
        return ok && id && key.second == juce::String (id);
    }
};
using Targets = std::map<Key, Target>;

// Walk the actual, still-live ancestry in order of strictly decreasing creation
// time. A stale link from a reused PID can never authorize a write by itself.
inline bool belongs (Process root, Process leaf, const std::vector<win_running::Link>& links)
{
    return win_tree::belongs(root,leaf,links,appBirth,GetCurrentProcessId());
}
template <class Getter>
inline juce::String identifier (Getter get)
{
    LPWSTR id {};
    const auto ok = get (&id) == S_OK;
    std::unique_ptr<wchar_t, decltype (&CoTaskMemFree)> release (id, CoTaskMemFree);
    return ok && id ? juce::String (id) : juce::String {};
}

// The enumerator need not contain a just-created session. Retain the reported
// controls independently. A callback invalidates the packet multiplier before
// the next poll, but does no COM queries, allocation or device writes.
struct Scope
{
    const std::shared_ptr<std::atomic<Time>> revision;
    std::atomic<bool> changed { false }, overflow { false };
    bool unlisted {}; // owner thread only
    explicit Scope (std::shared_ptr<std::atomic<Time>> value) : revision (std::move (value)) {}
};
struct Created final : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                    IAudioSessionNotification, Microsoft::WRL::FtmBase>
{
    struct Slot
    {
        std::atomic<bool> claimed { false };
        std::atomic<IAudioSessionControl*> control { nullptr };
        ~Slot() { if (auto* p = control.load()) p->Release(); }
    };
    std::array<Slot, 32> slots {};
    std::shared_ptr<Scope> scope;
    HRESULT STDMETHODCALLTYPE OnSessionCreated (IAudioSessionControl* p) override
    {
        scope->changed.store (true);
        ++*scope->revision;
        if (p)
            for (auto& slot : slots)
                if (! slot.claimed.exchange (true))
                {
                    p->AddRef();
                    slot.control.store (p);
                    scope->changed.store (true);
                    ++*scope->revision;
                    return S_OK;
                }
        scope->overflow.store (true);
        scope->changed.store (true);
        ++*scope->revision;
        return S_OK;
    }
};
struct Subscription
{
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<Created> sink;
    bool attached {};
    ~Subscription() { if (attached) manager->UnregisterSessionNotification (sink.Get()); }

    bool complete (Process root, const juce::String& endpoint, const std::vector<win_running::Link>& links,
                   const Targets& found)
    {
        for (auto& slot : sink->slots)
        {
            auto* p = slot.control.load();
            if (! p)
            {
                if (slot.claimed.load()) return false;
                continue;
            }
            AudioSessionState state {};
            if (p->GetState (&state) != S_OK) return false;
            if (state == AudioSessionStateExpired)
            {
                slot.control.store (nullptr);
                p->Release();
                slot.claimed.store (false);
                continue;
            }
            if (state != AudioSessionStateActive) continue;
            ComPtr<IAudioSessionControl2> c;
            if (p->QueryInterface (IID_PPV_ARGS (&c)) != S_OK) return false;
            const auto system = c->IsSystemSoundsSession();
            if (system == S_OK) continue;
            DWORD pid {};
            if (system != S_FALSE || ! namesOwner (c->GetProcessId (&pid))) return false;
            const Process leaf { pid, appBirth (pid) };
            if (! belongs (root, leaf, links)) continue;
            const auto instance = identifier ([&] (auto id) { return c->GetSessionInstanceIdentifier (id); });
            auto where = found.find ({ endpoint, instance });
            if (where == found.end()) { sink->scope->unlisted = true; return false; }
            if (! leaf.same (where->second.leaf)) return false;
        }
        return true;
    }
};
struct Watch
{
    std::shared_ptr<Scope> scope;
    std::map<juce::String, std::unique_ptr<Subscription>> devices;
    explicit Watch (const std::shared_ptr<std::atomic<Time>>& revision)
        : scope (std::make_shared<Scope> (revision)) {}
    bool attach (const juce::String& endpoint, const ComPtr<IAudioSessionManager2>& manager)
    {
        if (devices.count (endpoint)) return true;
        auto& sub = devices[endpoint];
        sub = std::make_unique<Subscription>();
        sub->manager = manager;
        sub->sink = Microsoft::WRL::Make<Created>();
        if (! sub->sink) return false;
        sub->sink->scope = scope;
        sub->attached = manager->RegisterSessionNotification (sub->sink.Get()) == S_OK;
        return sub->attached;
    }
    bool complete (Process root, const std::vector<win_running::Link>& links, const Targets& found)
    {
        if (scope->overflow.load()) return false;
        for (const auto& pair : devices)
            if (! pair.second->complete (root, pair.first, links, found)) return false;
        return true;
    }
};

// Recovery is by exact endpoint + instance + still-live owner even when
// inactive. New adjustments require a confirmed active, private tree instead.
// `anyProcess` follows the same app on the same device instead: see sameApplication.
inline bool scan (Process root, Targets& found, const Record* pending = nullptr, Watch* watch = nullptr,
                  bool anyProcess = false)
{
    const auto links = pending ? std::vector<win_running::Link> {} : win_running::parentLinks();
    if (! pending && (links.empty() || appBirth (root.pid) != root.birth)) return false;
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDeviceCollection> outputs;
    UINT n {};
    if (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS (&devices)) != S_OK
        || devices->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &outputs) != S_OK
        || outputs->GetCount (&n) != S_OK) return false;
    for (UINT i = 0; i < n; ++i)
    {
        ComPtr<IMMDevice> output;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        int count {};
        if (outputs->Item (i, &output) != S_OK) return false;
        const auto endpoint = identifier ([&] (auto id) { return output->GetId (id); });
        if (endpoint.isEmpty()) return false;
        if (pending && pending->key.first != endpoint) continue;
        if (output->Activate (__uuidof (IAudioSessionManager2), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**> (manager.GetAddressOf())) != S_OK
            || (watch && ! watch->attach (endpoint, manager))
            || manager->GetSessionEnumerator (&sessions) != S_OK || sessions->GetCount (&count) != S_OK) return false;
        for (int j = 0; j < count; ++j)
        {
            Target target;
            ComPtr<IAudioSessionControl> base;
            AudioSessionState state {};
            if (sessions->GetSession (j, &base) != S_OK || base.As (&target.control) != S_OK
                || base->GetState (&state) != S_OK) return false;
            if (state == AudioSessionStateExpired || (! pending && state != AudioSessionStateActive)) continue;
            const auto system = target.control->IsSystemSoundsSession();
            if (system == S_OK) continue;
            if (system != S_FALSE) return false;
            const auto instance = identifier ([&] (auto id) { return target.control->GetSessionInstanceIdentifier (id); });
            if (instance.isEmpty()) return false;
            if (pending && ! anyProcess && pending->key.second != instance) continue;
            DWORD pid {};
            // For a shared session this is the creator: see namesOwner.
            if (! namesOwner (target.control->GetProcessId (&pid)))
            {
                if (anyProcess) continue; // another app's session decides nothing here
                return false;
            }
            if (pid <= 1 || pid == GetCurrentProcessId()) continue;
            if (pending && anyProcess && ! sameApplication (pending->key.second.toStdString(), pending->leaf.pid,
                                                            instance.toStdString(), pid)) continue;
            target.endpoint = output;
            target.leaf = { pid, appBirth (pid) };
            if (pending ? ! anyProcess && ! pending->leaf.same (target.leaf) : ! belongs (root, target.leaf, links)) continue;
            if (base.As (&target.volume) != S_OK
                || ! found.emplace (Key { endpoint, instance }, std::move (target)).second) return false;
        }
    }
    return ! watch || watch->complete (root, links, found);
}

struct Events final : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                   IAudioSessionEvents, Microsoft::WRL::FtmBase>
{
    GUID ours {};
    std::shared_ptr<std::atomic<Time>> revision;
    std::atomic<bool> external { false }, disconnected { false };
    std::atomic<float> last {};
    SliderObservation slider;
    std::shared_ptr<std::atomic<std::uint64_t>> changes;
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged (float value, BOOL, LPCGUID context) override
    {
        const auto previous = last.exchange (value);
        if (! context || ! IsEqualGUID (*context, ours))
        {
            // After handoff a poll may have seen a move that never notified us.
            // Compare with the most recent observation, not just the last event.
            if (value != previous) external.store (true);
            if (changes && external.load()) slider.observe (value, *changes);
        }
        ++*revision;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSessionDisconnected (AudioSessionDisconnectReason) override
    {
        disconnected.store (true); ++*revision; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnStateChanged (AudioSessionState state) override
    {
        if (state == AudioSessionStateExpired) disconnected.store (true);
        ++*revision; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged (DWORD, float*, DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged (LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged (LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged (LPCGUID, LPCGUID) override { return S_OK; }
};
}

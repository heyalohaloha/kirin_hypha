#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include "../HyphaJsonText.h"
#include "PostAppWinCapture.h"
#include "WinAppReaderFenceWait.h"
#include "WinAppPacketContinuity.h"
#include "PostAppWinRestore.h"
#include "PostAppWinDirectPolicy.h"
#include "PostAppWinRecoveryPolicy.h"
#include <thread>
#include <memory>
#include <map>
#include <vector>
#include <string>
#include "AppCompareRefOutput.h"
#include "../live_compare/CallbackWallClock.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <winver.h>
#include <shellapi.h>
#include <propsys.h>
// Defines PKEY_AppUserModel_ID here: it is in no library this target links.
#include <initguid.h>
#include <propkey.h>
#include <wrl.h>
#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <cwchar>
#include "PostHelperRefControl.h"
#include "PostAppWinAppIdentity.cpp.inc"
#include "PostAppWinRunningApps.cpp.inc"

namespace hypha::app_compare
{
namespace
{
using Microsoft::WRL::ComPtr;
namespace wire = kirin::app_compare::wire;
using End = WinCaptureEnd;

struct Apartment
{
    const HRESULT result = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED (result)) CoUninitialize(); }
};
struct Handle
{
    explicit Handle (HANDLE h = nullptr) : value (h) {}
    Handle (const Handle&) = delete;
    Handle& operator= (const Handle&) = delete;
    ~Handle() { if (value != nullptr) CloseHandle (value); }
    HANDLE value;
};
bool sameUser (HANDLE process) noexcept
{
    struct User
    {
        alignas (TOKEN_USER) std::array<BYTE, sizeof (TOKEN_USER) + SECURITY_MAX_SID_SIZE> bytes {};
        PSID read (HANDLE p) noexcept
        {
            Handle token;
            DWORD used = 0;
            if (! OpenProcessToken (p, TOKEN_QUERY, &token.value)
                || ! GetTokenInformation (token.value, TokenUser, bytes.data(),
                                          static_cast<DWORD> (bytes.size()), &used)) return nullptr;
            auto sid = reinterpret_cast<const TOKEN_USER*> (bytes.data())->User.Sid;
            return IsValidSid (sid) ? sid : nullptr;
        }
    } a, b;
    auto ours = a.read (GetCurrentProcess());
    auto theirs = b.read (process);
    return ours && theirs && EqualSid (ours, theirs);
}
bool identify (std::int64_t pid, Handle& handle, std::uint64_t& birth) noexcept
{
    if (pid <= 1 || pid > INT_MAX || pid == GetCurrentProcessId()) return false;
    handle.value = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE,
                                static_cast<DWORD> (pid));
    FILETIME created {}, exited {}, kernel {}, user {};
    if (! handle.value || ! GetProcessTimes (handle.value, &created, &exited, &kernel, &user)
        || ! sameUser (handle.value) || WaitForSingleObject (handle.value, 0) != WAIT_TIMEOUT)
        return false;
    birth = (std::uint64_t (created.dwHighDateTime) << 32u) | created.dwLowDateTime;
    return birth != 0;
}
juce::String localPath (HANDLE h)
{
    std::vector<wchar_t> path (32768);
    auto length = static_cast<DWORD> (path.size());
    if (! QueryFullProcessImageNameW (h, 0, path.data(), &length) || length < 3
        || path[1] != L':' || path[2] != L'\\') return {};
    // Do not ask the network for version resources or icons.
    const wchar_t root[] { path[0], L':', L'\\', 0 };
    const auto drive = GetDriveTypeW (root);
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE) return {};
    return juce::String (path.data(), static_cast<size_t> (length));
}
juce::String displayName (const juce::String& path, bool desktop)
{
    DWORD ignored = 0;
    const auto size = GetFileVersionInfoSizeW (path.toWideCharPointer(), &ignored);
    if (size > 0 && size <= 2u * 1024u * 1024u)
    {
        std::vector<BYTE> data (size);
        void* raw = nullptr;
        UINT count = 0;
        if (GetFileVersionInfoW (path.toWideCharPointer(), 0, size, data.data())
            && VerQueryValueW (data.data(), L"\\VarFileInfo\\Translation", &raw, &count))
        {
            const auto* pair = static_cast<const WORD*> (raw);
            for (UINT i = 0; i + 1 < count / sizeof (WORD); i += 2)
            {
                wchar_t key[96] {};
                std::swprintf (key, 96, L"\\StringFileInfo\\%04x%04x\\FileDescription",
                               static_cast<unsigned> (pair[i]), static_cast<unsigned> (pair[i+1]));
                void* item = nullptr;
                UINT chars = 0;
                if (VerQueryValueW (data.data(), key, &item, &chars) && item && chars > 1)
                {
                    auto name = juce::String (static_cast<const wchar_t*> (item), chars).trim();
                    if (name.isNotEmpty()) return name;
                }
            }
        }
    }
    const auto file = path.fromLastOccurrenceOf ("\\", false, false);
    return desktop && file.length() > 4 && file.endsWithIgnoreCase (".exe")
         ? file.dropLastCharacters (4) : file;
}

// The OS completes asynchronously, sometimes before the initiating call returns.
// The callback owns no processor, owner, UI or audio-route pointer.
class Activation final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IActivateAudioInterfaceCompletionHandler, Microsoft::WRL::FtmBase>
{
public:
    HRESULT STDMETHODCALLTYPE ActivateCompleted (IActivateAudioInterfaceAsyncOperation* op) override
    {
        ComPtr<IUnknown> object;
        HRESULT activation = E_FAIL;
        result = op ? op->GetActivateResult (&activation, object.GetAddressOf()) : E_POINTER;
        if (SUCCEEDED (result)) result = activation;
        if (SUCCEEDED (result)) result = object ? object.As (&client) : E_POINTER;
        ready.store (true, std::memory_order_release);
        return S_OK;
    }
    AUDIOCLIENT_ACTIVATION_PARAMS parameters {};
    PROPVARIANT property {};
    ComPtr<IAudioClient> client;
    HRESULT result = E_FAIL;
    std::atomic<bool> ready { false };
};

End error (HRESULT hr) noexcept
{
    if (hr == E_ACCESSDENIED) return End::denied;
    // Actual endpoint invalidation is not proof that Windows changed the default.
    if (hr == AUDCLNT_E_DEVICE_INVALIDATED) return End::outputInvalidated;
    return End::unavailable;
}
struct Priority
{
    DWORD index {};
    HANDLE task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &index);
    ~Priority() { if (task) AvRevertMmThreadCharacteristics (task); }
};

#include "PostAppWinCapture.cpp.inc"
} // namespace

juce::String winAppPath (std::int64_t pid)
{
    Handle process;
    std::uint64_t birth {};
    return identify (pid, process, birth) ? localPath (process.value) : juce::String {};
}
bool winCurrentSource (const WinAppSource& source) noexcept
{
    Handle process;
    std::uint64_t birth {};
    return identify (source.pid, process, birth) && birth == source.birth100ns;
}

namespace
{
std::uint64_t appBirth (DWORD pid) noexcept
{
    Handle process;
    std::uint64_t birth = 0;
    return win_running::thisSession (pid) && identify (pid, process, birth) ? birth : 0;
}

#include "PostAppWinDirectSessions.cpp.inc"
#include "PostAppWinDirectJournal.cpp.inc"
#include "PostAppWinDirectWorker.cpp.inc"

std::vector<win_running::Identity> activeForRanking(bool strictSingle=false,bool* completeOut=nullptr)
{
    std::vector<win_running::Identity> active;
    if(completeOut)*completeOut=false;
    bool fully=true;
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDeviceCollection> speakers;
    UINT speakerCount = 0;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS (devices.GetAddressOf())))
        || FAILED (devices->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, speakers.GetAddressOf()))
        || FAILED (speakers->GetCount (&speakerCount))) return active;
    // A session on a non-default output should also rank its app first.
    for (UINT out = 0; out < speakerCount; ++out)
    {
        ComPtr<IMMDevice> speaker;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        int count = 0;
        if (FAILED (speakers->Item (out, speaker.GetAddressOf()))
            || FAILED (speaker->Activate (__uuidof (IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                          reinterpret_cast<void**> (manager.GetAddressOf())))
            || FAILED (manager->GetSessionEnumerator (sessions.GetAddressOf()))
            || FAILED (sessions->GetCount (&count))) { fully=false; continue; }
        for (int i = 0; i < count; ++i)
        {
            ComPtr<IAudioSessionControl> base;
            ComPtr<IAudioSessionControl2> session;
            AudioSessionState state {};
            DWORD pid = 0;
            if (FAILED (sessions->GetSession (i, base.GetAddressOf())) || FAILED (base.As (&session))
                || FAILED (session->GetState (&state))) { fully=false; continue; }
            if(state != AudioSessionStateActive) continue;
            // For a shared session this PID names its creator only. This is a
            // sort hint, not proof for taking ownership of any session setting.
            constexpr HRESULT noSingleProcess = 0x0889000D;
            const auto who = session->GetProcessId (&pid);
            const auto system = session->IsSystemSoundsSession();
            if(strictSingle && system != S_OK && (system != S_FALSE || who != S_OK)) fully=false;
            if ((who != S_OK && (strictSingle || who != noSingleProcess)) || pid <= 1
                || system != S_FALSE
                || std::any_of (active.begin(), active.end(), [pid] (const auto& s) { return s.pid == pid; }))
                continue;
            if (const auto birth = appBirth (pid)) active.push_back ({ pid, birth });
        }
    }
    if(completeOut)*completeOut=fully;
    return active;
}
#include "PostAppWinMinimizedIdentity.cpp.inc"
} // namespace

void recoverWinAppVolume() noexcept
{
    try
    {
        if (! direct::Journal::location().existsAsFile()) return; // nothing is lowered
        Apartment apartment;
        if (SUCCEEDED (apartment.result)) direct::recover();
    }
    catch (...) {} // no confirmed restoration: preserve the journal
}

bool winVolumeNeedsHand() noexcept { return direct::ambiguous.load() || direct::broken.load(); }
void winVolumeChoiceStarted() noexcept { direct::broken.store (false); }

std::vector<WinAppSource> winActiveAppSources (bool& complete)
{
    // Called on the existing listing worker. A visible app need not yet have
    // opened a render session; endpoint failures only remove the ranking hint.
    Apartment apartment;
    const bool com = SUCCEEDED (apartment.result);
    const win_running::Exclusions excluded;
    std::vector<win_running::Row> rows;
    const auto windows = win_running::visibleWindows (complete);
    std::vector<win_running::Identity> strictActive;
    if(com && std::any_of(windows.begin(),windows.end(),[](const auto& w){return w.needsPackagedResolution;}))
    {
        bool certain=false;
        strictActive=activeForRanking(true,&certain);
        if(!certain)strictActive.clear(); // no unique audio inference from an incomplete endpoint scan
    }
    for (auto window : windows)
    {
        if(window.needsPackagedResolution && (!com || !minimized_listing::resolve(window,excluded,strictActive))) continue;
        const auto pid = window.pid;
        if (! win_running::thisSession (pid)
            || std::any_of (rows.begin(), rows.end(), [pid] (const auto& row) { return row.source.pid == pid; }))
            continue;
        Handle process;
        std::uint64_t birth {};
        if (! identify (pid, process, birth)) continue;
        const auto path = localPath (process.value);
        if (excluded.excludes (pid, path)) continue;
        if (window.child || window.needsPackagedResolution)
        {
            UINT32 length = 0;
            if (GetPackageFullName (process.value, &length, nullptr) != ERROR_INSUFFICIENT_BUFFER
                || length < 2) continue;
        }
        const auto app = com ? win_identity::resolve (process.value, pid, birth) : win_identity::Identity {};
        const auto name = app.title.isNotEmpty() ? app.title : displayName (path, app.desktop);
        PostAppSnapshot::DisplayName label {};
        name.copyToUTF8 (label.data(), label.size());
        if (! label[0] || ! window.current() || WaitForSingleObject (process.value, 0) != WAIT_TIMEOUT)
            continue;
        rows.push_back ({ { pid, birth, juce::String::fromUTF8 (label.data()) }, window, false });
    }
    if (! rows.empty()) win_running::rank (rows, com ? activeForRanking() : std::vector<win_running::Identity> {}, excluded.shell, appBirth);
    std::vector<WinAppSource> sources;
    sources.reserve (rows.size());
    for (auto& row : rows)
        if (row.window.current() && winCurrentSource (row.source)
            && (!row.window.needsPackagedResolution || minimized_listing::current(row.window,excluded,row.source.birth100ns)))
        {
            row.source.audioSessionActive = row.active;
            // The picker uses a transient image, not shell/GDI lookup on the host UI thread.
            row.source.pickerIcon = postAppIcon (row.source.pid, 20);
            if (! row.window.current() || ! winCurrentSource (row.source)
                || (row.window.needsPackagedResolution && ! minimized_listing::current(row.window,excluded,row.source.birth100ns)))
                continue;
            sources.push_back (std::move (row.source));
        }
    return sources;
}

WinCaptureEnd runWinAppCapture (const WinAppSource& source, std::uint32_t rate, std::uint64_t epoch,
                               std::uint64_t hostGeneration, RefOutput& route, const std::atomic<bool>& cancel, WinCaptureSink& sink)
{
    Apartment apartment;
    if (FAILED (apartment.result) || (rate != 44100 && rate != 48000 && rate != 96000))
        return End::unavailable;
    Handle process;
    std::uint64_t birth {};
    if (! identify (source.pid, process, birth) || birth != source.birth100ns) return End::sourceExited;
    if (cancel.load()) return End::stopped;
    Handle event (CreateEventW (nullptr, FALSE, FALSE, nullptr));
    if (! event.value) return End::unavailable;
    auto request = Microsoft::WRL::Make<Activation>();
    if (! request) return End::unavailable;
    auto& params = request->parameters;
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = source.pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    auto& property = request->property;
    property.vt = VT_BLOB;
    property.blob.cbSize = sizeof (params);
    property.blob.pBlobData = reinterpret_cast<BYTE*> (&params);
    ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
        __uuidof (IAudioClient), &property, request.Get(), operation.GetAddressOf());
    if (FAILED (hr)) return error (hr);
    if (! operation) return End::unavailable;

    // The asynchronous COM operation cannot be cancelled. The callback has an
    // independent lifetime and cannot start audio, even after timeout or stop.
    const auto start = GetTickCount64();
    while (! request->ready.load (std::memory_order_acquire))
    {
        if (cancel.load()) return End::stopped;
        if (WaitForSingleObject (process.value, 0) != WAIT_TIMEOUT) return End::sourceExited;
        if (GetTickCount64() - start > 5000) return End::timeout;
        Sleep (1);
    }
    if (FAILED (request->result)) return error (request->result);
    if (cancel.load()) return End::stopped;
    if (! winCurrentSource (source)) return End::sourceExited;
    auto* client = request->client.Get();
    if (! client) return End::unavailable;
    WAVEFORMATEX wave {};
    wave.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wave.nChannels = 2;
    wave.nSamplesPerSec = rate;
    wave.nBlockAlign = 8;
    wave.nAvgBytesPerSec = rate * 8u;
    wave.wBitsPerSample = 32;
    hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK
            | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        0, 0, &wave, nullptr);
    if (FAILED (hr)) return error (hr);
    ComPtr<IAudioCaptureClient> capture;
    hr = client->SetEventHandle (event.value);
    if (FAILED (hr)) return error (hr);
    hr = client->GetService (IID_PPV_ARGS (capture.GetAddressOf()));
    if (FAILED (hr)) return error (hr);
    if (! capture) return End::unavailable;
    Stream stream { route, epoch, hostGeneration };
    const bool armed = stream.arm (rate, cancel);
    if (! armed || cancel.load())
        return winStoppedSubmission (cancel.load(), WaitForSingleObject (process.value, 0) == WAIT_TIMEOUT);
    // Only the control worker changes session levels; capture reads an atomic snapshot.
    direct::Monitor monitor (source, cancel);
    Priority priority;
    if (! priority.task) return End::unavailable;
    if (cancel.load()) return End::stopped;
    hr = client->Start();
    if (FAILED (hr)) return error (hr);
    struct Stopper { IAudioClient* client; ~Stopper() { client->Stop(); } } stop { client };
    // Selection may precede playback; check the route and cancellation without inventing frames.
    bool receivedPayload = false;
    UINT64 qualifiedStamp = 0;
    float qualifiedFactor = 1.f;
    auto lastPacket = GetTickCount64();
    win_direct::DirectLeak leak;
    const auto reportVolume = [&]
    {
        sink.directVolume (leak.playing (GetTickCount64()) ? PostAppSnapshot::DirectVolume::unlowered
                               : monitor.note (qualifiedStamp, qualifiedFactor), monitor.userVolumeChanges());
    };
    while (! cancel.load())
    {
        if (WaitForSingleObject (process.value, 0) != WAIT_TIMEOUT) return End::sourceExited;
        if (monitor.recordsFull()) return End::recordsFull;
        if (monitor.volumesDiffer()) return End::volumesDiffer; // A is restored; zeros are not sent on
        const bool directGainKnown = monitor.gainVerified();
        if (! directGainKnown) { qualifiedStamp = 0; qualifiedFactor = 1.f; }
        reportVolume();
        if (! sink.service (stream.sequence != 0)) return End::stopped;
        if (! route.armedForIngress (epoch)) return End::unavailable;
        if (stream.continuity.recoveryExpired (live_compare::callbackWallNanos())) return End::timeout;
        // Read already-ready packets before judging idle time. The packet
        // continuity gate still rejects old timestamps and expired recovery.
        const auto waited = WaitForSingleObject (event.value, receivedPayload ? 1 : 16);
        if (waited == WAIT_TIMEOUT)
        {
            if (cancel.load()) return End::stopped;
            if (winPacketIdleExpired(receivedPayload, GetTickCount64(), lastPacket)) return End::timeout;
            continue;
        }
        if (waited != WAIT_OBJECT_0) return End::unavailable;
        while (! cancel.load())
        {
            UINT32 frames = 0;
            hr = capture->GetNextPacketSize (&frames);
            if (FAILED (hr)) return error (hr);
            if (frames == 0) break;
            BYTE* pcm = nullptr;
            DWORD flags = 0;
            UINT64 position = 0, qpc = 0;
            hr = capture->GetBuffer (&pcm, &frames, &flags, &position, &qpc);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
            if (FAILED (hr)) return error (hr);
            // Recheck the gain revision at the original packet timestamp.
            float applied = monitor.factor (qpc);
            const bool payload = ! (flags & AUDCLNT_BUFFERFLAGS_SILENT);
            leak.observe (GetTickCount64(), payload && win_direct::DirectLeak::sounds (pcm, frames),
                          monitor.gainVerified());
            // Before the reduction is confirmed the app is still heard from the
            // speakers at its own level. Pass silence then: it is neither played
            // twice nor counted as a match that the later reduction would shift.
            if (! monitor.confirms (qpc, applied)) flags |= AUDCLNT_BUFFERFLAGS_SILENT;
            const auto result = ! cancel.load() && WaitForSingleObject (process.value, 0) == WAIT_TIMEOUT
                ? stream.submit (pcm, frames, flags, position, qpc, applied) : WinAppPacketResult::ended;
            hr = capture->ReleaseBuffer (frames);
            if (FAILED (hr)) return error (hr);
            if (result == WinAppPacketResult::ended) return winStoppedSubmission (cancel.load(),
                WaitForSingleObject (process.value, 0) == WAIT_TIMEOUT, route.frameExpired());
            if (result == WinAppPacketResult::dropped) continue; // do not qualify this packet's gain
            if (payload) receivedPayload = true;
            qualifiedStamp = monitor.gainVerified() ? qpc : 0;
            qualifiedFactor = applied;
            reportVolume();
            lastPacket = GetTickCount64();
            if (! sink.service (true)) return End::stopped;
        }
        // An empty signalled event or dropped packets do not refresh lastPacket.
        // An accepted fresh packet already did; explicit cancellation wins.
        if (!cancel.load() && winPacketIdleExpired(receivedPayload, GetTickCount64(), lastPacket))
            return End::timeout;
    }
    return End::stopped;
}
}
#endif

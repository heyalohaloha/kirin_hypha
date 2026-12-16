#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include "PostAppWinCapture.h"
#include "PostAppWinRestore.h"
#include "PostAppWinDirectPolicy.h"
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
        result = op->GetActivateResult (&activation, object.GetAddressOf());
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

End error (HRESULT hr) noexcept { return hr == E_ACCESSDENIED ? End::denied : End::unavailable; }
struct Priority
{
    DWORD index {};
    HANDLE task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &index);
    ~Priority() { if (task) AvRevertMmThreadCharacteristics (task); }
};

struct Stream
{
    RefOutput& route;
    const std::uint64_t epoch;
    RefOutput::Format format {};
    LARGE_INTEGER frequency {};
    std::uint64_t sequence {};
    std::uint64_t streamFrame {}; // contiguous frame count from the first packet
    std::array<std::uint8_t, wire::headerBytes + wire::maxBodyBytes> bytes {};
    ~Stream() { if (route.armedForIngress (epoch)) route.stop(); SecureZeroMemory (bytes.data(), bytes.size()); }

    bool arm (std::uint32_t rate, const std::atomic<bool>& cancelled)
    {
        GUID id {};
        if (epoch == 0 || epoch > UINT32_MAX || FAILED (CoCreateGuid (&id))
            || ! QueryPerformanceFrequency (&frequency) || frequency.QuadPart <= 0) return false;
        std::memcpy (&format.id.sessionLow, &id, 8);
        std::memcpy (&format.id.sessionHigh, id.Data4, 8);
        format.id.generation = static_cast<std::uint32_t> (epoch);
        format.id.formatGeneration = 1;
        format.rateHz = rate;
        format.clockDomain = 1; // QPC mapped to the same steady clock as POST.
        format.layout = wire::Layout::stereoLR;
        format.maximumAgeNs = 200000000ull;
        format.discardWindowsBacklog = true; // missing host callback, not a gap in WASAPI
        for (int i = 0; i < 100 && ! cancelled.load(); ++i)
        {
            if (route.readerFenced() && route.armQuiescent (format, epoch, true)) return true;
            Sleep (1);
        }
        return false;
    }

    bool submit (const BYTE* data, UINT32 frames, DWORD flags, UINT64 position, UINT64 qpc, float& factor) noexcept
    {
        const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        LARGE_INTEGER ticks {};
        if ((! silent && ! data) || ! frames || ! qpc || ! QueryPerformanceCounter (&ticks)
            || (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)
            || (sequence && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY))) return false;
        const auto now = live_compare::callbackWallNanos();
        const auto tick100ns = static_cast<std::uint64_t> (
            static_cast<long double> (ticks.QuadPart) * 10000000.0L / frequency.QuadPart);
        if (qpc > tick100ns || tick100ns - qpc > format.maximumAgeNs / 100u) return false;
        const auto elapsed = (tick100ns - qpc) * 100u;
        if (elapsed >= now) return false;
        // WASAPI process loopback reports a device position that stays 0 (12-15 Windows: pos1=pos2=0),
        // so the receiver refused the second block as out of sequence. DATA_DISCONTINUITY is refused
        // above, so count the delivered frames ourselves.
        factor = silent ? 1.f : win_direct::safePacketFactor (data, frames, factor);
        if (sequence == 0) streamFrame = position;
        for (UINT32 offset = 0; offset < frames;)
        {
            const auto count = (std::min) (wire::maxFrames, frames - offset);
            const auto body = static_cast<std::uint32_t> (wire::audioHeaderBytes + count * 8u);
            const auto total = wire::headerBytes + body;
            if (! route.armedForIngress (epoch)
                || ! wire::writeEnvelope (bytes.data(), total, wire::Kind::audio, format.id, body)) return false;
            auto* p = bytes.data() + wire::headerBytes;
            wire::store64 (p, ++sequence);
            wire::store64 (p + 8, streamFrame + offset);
            wire::store64 (p + 16, now - elapsed + 1000000000ull * offset / format.rateHz);
            wire::store32 (p + 24, count);
            wire::store32 (p + 28, format.rateHz);
            wire::store32 (p + 32, count * 8u);
            wire::store32 (p + 36, format.clockDomain);
            p[40] = static_cast<std::uint8_t> (format.layout);
            p[41] = wire::timestampValid;
            p[42] = wire::pcmFloat32;
            auto* pcm = p + wire::audioHeaderBytes;
            if (silent) std::memset (pcm, 0, count * 8u);
            else if (! win_direct::correct (pcm, data + static_cast<size_t> (offset) * 8u, count, factor))
                return false;
            const auto submitted = live_compare::callbackWallNanos();
            if (! (sequence == 1 ? route.inputFirstApprovedProductFrame (epoch, bytes.data(), total, submitted)
                                 : route.input (bytes.data(), total, submitted))) return false;
            offset += count;
        }
        streamFrame += frames;
        return true;
    }
};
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

std::vector<win_running::Identity> activeForRanking()
{
    std::vector<win_running::Identity> active;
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
            || FAILED (sessions->GetCount (&count))) continue;
        for (int i = 0; i < count; ++i)
        {
            ComPtr<IAudioSessionControl> base;
            ComPtr<IAudioSessionControl2> session;
            AudioSessionState state {};
            DWORD pid = 0;
            if (FAILED (sessions->GetSession (i, base.GetAddressOf())) || FAILED (base.As (&session))
                || FAILED (session->GetState (&state)) || state != AudioSessionStateActive)
                continue;
            // For a shared session this PID names its creator only. This is a
            // sort hint, not proof for taking ownership of any session setting.
            constexpr HRESULT noSingleProcess = 0x0889000D;
            const auto who = session->GetProcessId (&pid);
            if ((who != S_OK && who != noSingleProcess) || pid <= 1
                || session->IsSystemSoundsSession() != S_FALSE
                || std::any_of (active.begin(), active.end(), [pid] (const auto& s) { return s.pid == pid; }))
                continue;
            if (const auto birth = appBirth (pid)) active.push_back ({ pid, birth });
        }
    }
    return active;
}
} // namespace

void recoverWinAppVolume() noexcept
{
    try
    {
        Apartment apartment;
        if (SUCCEEDED (apartment.result)) direct::recover();
    }
    catch (...) {} // no confirmed restoration: preserve the journal
}

std::vector<WinAppSource> winActiveAppSources()
{
    // Called on the existing listing worker. A visible app need not yet have
    // opened a render session; endpoint failures only remove the ranking hint.
    Apartment apartment;
    const bool com = SUCCEEDED (apartment.result);
    const win_running::Exclusions excluded;
    std::vector<win_running::Row> rows;
    for (const auto& window : win_running::visibleWindows())
    {
        const auto pid = window.pid;
        if (! win_running::thisSession (pid)
            || std::any_of (rows.begin(), rows.end(), [pid] (const auto& row) { return row.source.pid == pid; }))
            continue;
        Handle process;
        std::uint64_t birth {};
        if (! identify (pid, process, birth)) continue;
        const auto path = localPath (process.value);
        if (excluded.excludes (pid, path)) continue;
        if (window.child)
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
    if (com && ! rows.empty()) win_running::rank (rows, activeForRanking(), excluded.shell, appBirth);
    std::vector<WinAppSource> sources;
    sources.reserve (rows.size());
    for (auto& row : rows)
        if (row.window.current() && winCurrentSource (row.source)) sources.push_back (std::move (row.source));
    return sources;
}

WinCaptureEnd runWinAppCapture (const WinAppSource& source, std::uint32_t rate, std::uint64_t epoch,
                               RefOutput& route, const std::atomic<bool>& cancel, WinCaptureSink& sink)
{
    Apartment apartment;
    if (FAILED (apartment.result) || (rate != 44100 && rate != 48000 && rate != 96000))
        return End::unavailable;
    Handle process;
    std::uint64_t birth {};
    if (! identify (source.pid, process, birth) || birth != source.birth100ns) return End::sourceExited;
    if (cancel.load()) return End::stopped;
    // The event must outlive the client that holds its handle.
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
    if (FAILED (client->SetEventHandle (event.value))
        || FAILED (client->GetService (IID_PPV_ARGS (capture.GetAddressOf())))) return End::unavailable;
    Stream stream { route, epoch };
    if (! stream.arm (rate, cancel) || cancel.load()) return End::unavailable;
    // Only the dedicated control worker enumerates sessions, journals changes
    // or writes individual levels. The capture path reads an atomic snapshot.
    direct::Monitor monitor (source, cancel);
    Priority priority;
    if (! priority.task) return End::unavailable;
    hr = client->Start();
    if (FAILED (hr)) return error (hr);
    struct Stopper { IAudioClient* client; ~Stopper() { client->Stop(); } } stop { client };
    // The selection may precede playback. Keep cancellation, process lifetime
    // and route checks live without inventing frames during this wait.
    bool receivedPayload = false;
    UINT64 qualifiedStamp = 0;
    float qualifiedFactor = 1.f;
    auto lastPacket = GetTickCount64();
    while (! cancel.load())
    {
        if (WaitForSingleObject (process.value, 0) != WAIT_TIMEOUT) return End::sourceExited;
        const bool directGainKnown = monitor.gainVerified();
        // Worker trouble is not capture failure or permission to boost.
        if (! directGainKnown) { qualifiedStamp = 0; qualifiedFactor = 1.f; }
        sink.directVolume (monitor.note (qualifiedStamp, qualifiedFactor));
        if (! sink.service (stream.sequence != 0)) return End::stopped;
        if (! route.armedForIngress (epoch)) return End::unavailable;
        if (receivedPayload && GetTickCount64() - lastPacket > 3000) return End::timeout;
        const auto waited = WaitForSingleObject (event.value, receivedPayload ? 1 : 16);
        if (waited == WAIT_TIMEOUT) continue;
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
            // Take a fresh revision check at the original packet timestamp;
            // submit can return a safer actual gain for the entire packet.
            float applied = monitor.factor (qpc);
            const auto ok = ! cancel.load() && WaitForSingleObject (process.value, 0) == WAIT_TIMEOUT
                         && stream.submit (pcm, frames, flags, position, qpc, applied);
            hr = capture->ReleaseBuffer (frames);
            if (FAILED (hr)) return error (hr);
            if (! ok) return WaitForSingleObject (process.value, 0) == WAIT_TIMEOUT
                                  ? End::unavailable : End::sourceExited;
            if (! (flags & AUDCLNT_BUFFERFLAGS_SILENT)) receivedPayload = true;
            qualifiedStamp = monitor.gainVerified() ? qpc : 0;
            qualifiedFactor = applied;
            sink.directVolume (monitor.note (qualifiedStamp, qualifiedFactor));
            lastPacket = GetTickCount64();
            if (! sink.service (true)) return End::stopped;
        }
    }
    return End::stopped;
}
}
#endif

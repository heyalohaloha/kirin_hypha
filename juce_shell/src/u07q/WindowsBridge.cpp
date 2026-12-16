#include "Bridge.h"

#if defined(_WIN32) && defined(U07Q_RUNTIME_BRIDGE)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <cwchar>
#include <cstdio>
#include <cstring>

namespace hypha::u07q
{
namespace
{
const char moduleAnchor = 0;
std::atomic<const BridgeExportsV1*> published { nullptr };

struct Gate
{
    HANDLE mutex = nullptr;
    bool held = false;
    Gate() noexcept
    {
        wchar_t name[80] {};
        if (std::swprintf(name, sizeof(name) / sizeof(*name),
                          L"Local\\KirinHyphaU07QBridge-v1-%lu", GetCurrentProcessId()) <= 0) return;
        mutex = CreateMutexW(nullptr, FALSE, name);
        if (!mutex) return;
        const auto wait = WaitForSingleObject(mutex, 2000);
        held = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }
    ~Gate() { if (held) ReleaseMutex(mutex); if (mutex) CloseHandle(mutex); }
};

bool sameBytes(const wchar_t* left, const wchar_t* right) noexcept
{
    struct File
    {
        HANDLE h;
        explicit File(const wchar_t* path) : h(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ,
                 nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)) {}
        ~File() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
        bool plain() const noexcept
        {
            BY_HANDLE_FILE_INFORMATION info {};
            return h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, &info)
                && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
        }
    };
    const File a(left), b(right);
    LARGE_INTEGER an {}, bn {};
    if (!a.plain() || !b.plain() || !GetFileSizeEx(a.h, &an) || !GetFileSizeEx(b.h, &bn)
        || an.QuadPart != bn.QuadPart || an.QuadPart <= 0 || an.QuadPart > 128 * 1024 * 1024) return false;
    unsigned char aBuf[16384], bBuf[16384];
    for (auto leftToCompare = an.QuadPart; leftToCompare > 0;)
    {
        const DWORD count = leftToCompare > sizeof(aBuf) ? sizeof(aBuf) : static_cast<DWORD>(leftToCompare);
        DWORD ar = 0, br = 0;
        if (!ReadFile(a.h, aBuf, count, &ar, nullptr) || !ReadFile(b.h, bBuf, count, &br, nullptr)
            || ar != count || br != count || std::memcmp(aBuf, bBuf, count) != 0) return false;
        leftToCompare -= count;
    }
    return true;
}

const BridgeExportsV1* loadBridge() noexcept
{
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                            | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&moduleAnchor), &self))
        return nullptr;

    wchar_t candidate[32768] {};
    constexpr wchar_t file[] = L"KirinU07QBridge.dll";
    const auto length = GetModuleFileNameW(self, candidate, static_cast<DWORD>(sizeof(candidate) / sizeof(*candidate)));
    if (length == 0 || length >= sizeof(candidate) / sizeof(*candidate)) return nullptr;
    auto* slash = std::wcsrchr(candidate, L'\\');
    if (!slash || slash + sizeof(file) / sizeof(*file) >= candidate + sizeof(candidate) / sizeof(*candidate))
        return nullptr;
    std::wmemcpy(slash + 1, file, sizeof(file) / sizeof(*file));

    // Serialize PRE and POST (two modules) so separate byte-identical
    // adjacent copies reuse a single registry, never two Rust heaps.
    const Gate gate;
    if (!gate.held) return nullptr;
    HMODULE dll = nullptr;
    const auto reused = GetModuleHandleExW(0, file, &dll) != FALSE;
    if (!reused)
        dll = LoadLibraryExW(candidate, nullptr,
                             LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return nullptr;

    wchar_t loaded[32768] {};
    const auto actual = GetModuleFileNameW(dll, loaded, static_cast<DWORD>(sizeof(loaded) / sizeof(*loaded)));
    if (actual > 0 && actual < sizeof(loaded) / sizeof(*loaded)
        && (CompareStringOrdinal(candidate, -1, loaded, -1, TRUE) == CSTR_EQUAL
            || (reused && sameBytes(candidate, loaded))))
    {
        using Getter = const BridgeExportsV1* (*)() noexcept;
        const auto get = reinterpret_cast<Getter>(GetProcAddress(dll, "kirin_u07q_get_bridge_v1"));
        const auto* table = get ? get() : nullptr;
        if (table && table->abi == bridgeAbiV1 && table->size == sizeof(BridgeExportsV1)
            && table->audit && table->tinyAudit && table->stopAck && table->registry && table->makeRun)
        {
            const auto& a = table->calls;
            if (a.create && a.prepare && a.poll && a.conclude && a.destroy
                && a.post_rt_block && a.post_rt_block_f64 && a.post_rt_invalidate
                && a.pre_rt_block && a.pre_rt_block_f64 && a.pre_rt_invalidate
                && a.trial_post && a.trial_pre && a.trial_ready && a.trial_reclaimed
                && a.trial_release_tail && a.trial_service && a.trial_start && a.trial_stop)
                return table; // intentionally retain DLL until process exit
        }
    }
    FreeLibrary(dll);
    return nullptr;
}
}

bool ensureBridge() noexcept
{
    // C++ static initialization serializes this attempt within the module.
    // All callers are control paths. A missing/invalid image is not retried.
    static const bool ready = [] {
        const auto* table = loadBridge();
        if (table) published.store(table, std::memory_order_release);
        return table != nullptr;
    }();
    return ready;
}

bool bridgeReady() noexcept { return published.load(std::memory_order_acquire) != nullptr; }
const Api& bridgeApi() noexcept { return published.load(std::memory_order_acquire)->calls; }
void destroyBridgeSession(Session* session) noexcept { bridgeApi().destroy(session); }
Registry& registry() { return published.load(std::memory_order_acquire)->registry(); }
std::shared_ptr<Run> makeRun(Session* session, const receipts::Binding& binding, std::uint32_t process)
{
    return published.load(std::memory_order_acquire)->makeRun(session, binding, process);
}
std::uint8_t interruptedPreStopAck(const KirinSignalTrialOwner* owner)
{
    return published.load(std::memory_order_acquire)->stopAck(owner);
}
std::uint8_t concludeWithTinyAudit(Session* session, KirinSignalTrialOwner* owner, const float* a, const float* b,
                                  std::size_t count, std::int64_t start, std::int64_t end, TinyTapAudit* audit)
{
    return published.load(std::memory_order_acquire)->tinyAudit(session, owner, a, b, count, start, end, audit);
}
}
#endif

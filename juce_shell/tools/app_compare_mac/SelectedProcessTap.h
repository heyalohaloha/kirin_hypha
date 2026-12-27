#pragma once
#include "TapFormat.h"
#include <memory>
#include <array>

namespace hypha::app_compare::mac
{
struct ProcessIdentity
{
    int pid = 0;
    std::uint64_t birthSeconds = 0;
    std::uint32_t birthMicroseconds = 0;
    std::uint32_t parentPid = 0;
};

// A launcher-owned QA process keeps both its birth identity and owner.
// A recycled PID, re-parenting or an unreadable lookup cannot stay selected.
constexpr bool sameOwnedProcess (ProcessIdentity selected, ProcessIdentity current) noexcept
{
    return selected.pid > 1 && selected.parentPid > 1 && selected.birthSeconds > 0
        && selected.birthMicroseconds < 1'000'000
        && selected.pid == current.pid && selected.parentPid == current.parentPid
        && selected.birthSeconds == current.birthSeconds
        && selected.birthMicroseconds == current.birthMicroseconds;
}

enum class StartResult { started, explicitStartRequired, targetUnavailable,
                         unsupported, permissionDenied, captureUnavailable };

// Select from the application's explicit picker; a PID alone is not a selection.
ProcessIdentity identifyProcess(int pid, int requiredParentPid = 0) noexcept;

// This is a borrowed view, not an owned recording. The installed producer must use a
// bounded, nonblocking memory-only sink; false invalidates the entire generation.
struct TapBlock
{
    Format format;
    const float* interleaved;
    std::uint32_t frames;
    std::uint64_t captureHostTicks;
    std::uint64_t generation;
};
using BlockSink = bool (*)(void*, const TapBlock&) noexcept;
using InvalidateSink = void (*)(void*, std::uint64_t) noexcept;

// A product source grant comes only from a currently authenticated picker
// confirmation. It cannot be re-created from a PID or persisted setting.
class PickerChosenSource final
{
public:
    PickerChosenSource() noexcept = default;
    PickerChosenSource(const PickerChosenSource&) = delete;
    PickerChosenSource& operator=(const PickerChosenSource&) = delete;
    PickerChosenSource(PickerChosenSource&& other) noexcept
        : selected(other.selected), epoch(other.epoch), host(other.host), displayName(other.displayName) { other.clear(); }
    bool hasSelection() const noexcept { return selected.pid > 1 && epoch != 0; }

private:
    PickerChosenSource(ProcessIdentity process, std::uint64_t generation, int parent, std::array<char,192> name) noexcept
        : selected(process), epoch(generation), host(parent), displayName(name) {}
    void clear() noexcept { selected = {}; epoch = 0; host = 0; displayName = {}; }
    ProcessIdentity selected {};
    std::uint64_t epoch = 0;
    int host = 0;
    std::array<char,192> displayName {};
    friend class ProductPickerRows;
    friend class HelperProductSelectionSession;
    friend class SelectedProcessTap;
};

class SelectedProcessTap final
{
public:
    SelectedProcessTap();
    ~SelectedProcessTap();
    SelectedProcessTap(const SelectedProcessTap&) = delete;
    SelectedProcessTap& operator=(const SelectedProcessTap&) = delete;

    // Only on the helper's serialized control thread. 'explicitStart' is the UI decision,
    // not an OS permission override. Core Audio owns the system-audio consent.
    StartResult start(ProcessIdentity selected, bool explicitStart, std::uint64_t generation,
                      BlockSink, InvalidateSink, void* context);
    // A distinct product entry. Consumes the one picker grant; successful
    // construction is not a portable permission receipt or output proof.
    StartResult startProduct(PickerChosenSource&&, std::uint64_t currentOffer,
                             BlockSink, InvalidateSink, void* context);
    // Called by the permission/lifecycle controller, independently of callback delivery.
    // Unknown or revoked authorization fails closed; this never starts a new tap.
    bool service(bool permissionStillKnown) noexcept;
    // False: macOS did not confirm that the callback has ended.
    bool stop() noexcept;
private:
    StartResult startImpl(ProcessIdentity, bool, std::uint64_t, int productHost,
                          BlockSink, InvalidateSink, void*);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}

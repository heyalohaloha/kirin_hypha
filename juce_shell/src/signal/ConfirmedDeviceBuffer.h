#pragma once
// The user's one-time confirmation of the DAW's audio device buffer, for a
// host whose plug-in API cannot report it (Cubase, Studio Pro, Sonar, Live,
// Bitwig VST3 and Windows Pro Tools AAX). Logic AU, REAPER VST3 and Mac Pro
// Tools keep their own host readback and never fall back to this.
//
// It is never chosen from a callback size, a wrapper maximum or a cached
// qualification value. The blocks arriving now only add items to the menu
// (some devices use a size outside the fixed list); the user still picks one. It binds to the current preparation of PRE and POST;
// a re-prepare of either side, a rate change or a withdrawal ends it, and the
// user confirms again (the project remembers the last choice to preselect it).
// Message thread only: the POST module owns one book behind a mutex. Never
// called from processBlock.
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string_view>

namespace hypha::signal_product::confirmed_buffer
{
using Word = std::uint64_t;

// Identity of the current confirmation in the module that owns the book, stored
// by whoever changes the book. A pair compares it at the head of every block.
inline std::atomic<Word> published {};

inline constexpr std::array<std::uint32_t, 13> choices {
    32, 64, 96, 128, 192, 256, 384, 441, 480, 512, 1024, 2048, 4096 };
constexpr bool listed (std::uint32_t frames) noexcept
{
    for (const auto c : choices)
        if (c == frames) return true;
    return false;
}

// Items made from the blocks arriving when the menu opened: 1, 2 and 4 times, and
// a half and a quarter (Studio Pro can process 1056 on a 528 device), plus one
// still-open question. Zero: no item.
using Offered = std::array<std::uint32_t, 6>;
inline constexpr std::uint32_t smallestSize = 16, largestSize = 4096;
constexpr bool sized (std::uint64_t frames) noexcept { return frames >= smallestSize && frames <= largestSize; }
constexpr bool holds (const Offered& offered, std::uint32_t frames) noexcept
{
    for (const auto c : offered)
        if (c == frames) return sized (frames);
    return false;
}
// The only values a confirmation takes: the fixed list, or an item shown.
constexpr bool accepts (const Offered& offered, std::uint32_t frames) noexcept
{ return listed (frames) || holds (offered, frames); }
constexpr void offer (Offered& offered, std::uint64_t frames) noexcept
{
    if (! sized (frames) || accepts (offered, static_cast<std::uint32_t> (frames))) return;
    for (std::size_t i = 0; i < offered.size(); ++i)
        if (offered[i] == 0) { offered[i] = static_cast<std::uint32_t> (frames); return; }
}
constexpr Offered arriving (std::uint32_t delivered) noexcept
{
    Offered out {};
    for (const std::uint64_t times : { 1u, 2u, 4u }) offer (out, delivered * times);
    for (const std::uint32_t parts : { 2u, 4u })
        if (delivered % parts == 0) offer (out, delivered / parts);
    return out;
}
// Menu position to value: the list, "the last choice", then the offered items.
constexpr std::uint32_t menuChoice (std::size_t index, const Offered& offered, std::uint32_t remembered) noexcept
{
    if (index < choices.size()) return choices[index];
    if (index == choices.size()) return remembered;
    index -= choices.size() + 1;
    return index < offered.size() ? offered[index] : 0;
}

// Whole executable names, as the Rust platform rows name the DAW's own audio
// process. wrapper: 1 AU, 2 VST3, 3 AAX. AU is eligible only for Studio Pro on
// macOS, whose AU has no host readback either. Logic AU reads the device itself.
constexpr bool numberedCubase (std::string_view name) noexcept
{
    if (name.substr (0, 6) != "Cubase") return false;
    auto rest = name.substr (6);
    if (rest.empty()) return true;
    if (rest.front() == ' ') rest.remove_prefix (1);
    if (rest.empty() || rest.size() > 2 || rest.front() == '0') return false;
    for (const char c : rest)
        if (c < '0' || c > '9') return false;
    return true;
}
constexpr bool windowsLive (std::string_view name) noexcept
{
    constexpr std::string_view prefix = "Ableton Live ";
    if (name.substr (0, prefix.size()) != prefix) return false;
    auto rest = name.substr (prefix.size());
    std::size_t digits = 0;
    while (digits < rest.size() && rest[digits] >= '0' && rest[digits] <= '9') ++digits;
    if (digits < 1 || digits > 2) return false;
    rest.remove_prefix (digits);
    while (! rest.empty())
    {
        if (rest.front() != ' ' || rest.size() == 1) return false;
        rest.remove_prefix (1);
        std::size_t letters = 0;
        while (letters < rest.size() && ((rest[letters] >= 'A' && rest[letters] <= 'Z')
                                         || (rest[letters] >= 'a' && rest[letters] <= 'z'))) ++letters;
        if (! letters) return false;
        rest.remove_prefix (letters);
    }
    return true;
}
constexpr bool bitwigEngine (std::string_view name) noexcept
{
    for (const std::string_view prefix : { std::string_view ("BitwigPluginHost-"), std::string_view ("BitwigAudioEngine-") })
        if (name.substr (0, prefix.size()) == prefix && name.size() > prefix.size())
        {
            for (const char c : name.substr (prefix.size()))
                if (! ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
                    return false;
            return true;
        }
    return false;
}
constexpr bool eligible (std::uint8_t wrapper, std::string_view name, bool windows) noexcept
{
    if (wrapper == 3) return windows && name == "ProTools";
    if (wrapper == 1) return ! windows && (name == "Studio Pro" || name == "Studio One");
    if (wrapper != 2) return false;
    return numberedCubase (name) || name == "Studio Pro" || name == "Studio One"
        || (windows && (name == "Sonar" || name == "Cakewalk" || name == "Cakewalk Sonar"))
        || (windows ? windowsLive (name) : name == "Live") || bitwigEngine (name);
}

#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
// Native tests only: a pair needs an approved family, and no book family is approved on every OS.
inline const char* testBookHost = nullptr;
#endif
// The confirmation two sides stand on, or 0 for a host that never uses the book.
// Decided from the host, not from whether the book could be read at the time.
template <class Host>
Word relied (const Host& pre, const Host& post) noexcept
{
   #if defined (_WIN32)
    constexpr bool windows = true;
   #else
    constexpr bool windows = false;
   #endif
    for (const Host* h : { &post, &pre })
    {
       #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
        if (testBookHost != nullptr && std::strcmp (h->executable, testBookHost) == 0) return h->deviceIdentity;
       #endif
        if (h->deviceIdentity && eligible (h->wrapper, std::string_view (h->executable), windows))
            return h->deviceIdentity;
    }
    return 0;
}

enum : unsigned { opRead = 1, opConfirm = 2, opWithdraw = 3, opPeek = 4 };
// opPeek only: the book could not be read now. Anything else is its answer.
inline constexpr std::uint32_t unreadable = 0xffffffffu;
struct Request
{
    char project[65] {}, instance[65] {}; // this endpoint (EndpointIdentity sizes)
    char executable[128] {};
    Word prepare {}, now {};
    std::uint32_t frames {}, rate {}, pid {};
    Offered offered {}; // opConfirm only: the items the menu showed
    std::uint8_t post {}, wrapper {}, windows {};
};
using Exchange = std::uint32_t (*) (unsigned op, const Request*, Word* identity, std::size_t size) noexcept;

constexpr bool filled (const char* text, std::size_t capacity) noexcept
{
    return text[0] != '\0' && text[capacity - 1] == '\0';
}

class Book
{
public:
    static constexpr std::size_t maxSides = 16;
    // PRE binds its own current preparation on its first read after the
    // press; a side that did not read in this window must be confirmed again.
    // A busy stopped host can leave PRE unreadable for several seconds.
    static constexpr Word joinWindowNs = 10000000000ull;
    Book() = default;

    bool confirm (const Request& r) noexcept
    {
        if (r.post != 1 || ! accepts (r.offered, r.frames) || ! usable (r)) return false;
        *this = Book { serials };
        active = true;
        ++serials;
        frames = r.frames; rate = r.rate; pid = r.pid; wrapper = r.wrapper; windows = r.windows;
        std::memcpy (executable, r.executable, sizeof (executable));
        confirmedAt = r.now;
        bind (r);
        return true;
    }
    // Frames and a non-zero identity shared by PRE and POST, or 0.
    std::uint32_t read (const Request& r, Word& identity) noexcept
    {
        identity = 0;
        if (! active || ! usable (r) || r.now < confirmedAt) return 0;
        // A different host has no standing to invalidate this preparation.
        if (r.pid != pid || std::strcmp (r.executable, executable) != 0) return 0;
        if (r.rate != rate || r.wrapper != wrapper || r.windows != windows)
        {
            withdraw(); // a new rate or format is a new preparation
            return 0;
        }
        bool known = false;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (std::strcmp (sides[i].project, r.project) || std::strcmp (sides[i].instance, r.instance)) continue;
            if (sides[i].prepare != r.prepare)
            {
                withdraw(); // the host re-prepared this side
                return 0;
            }
            known = true;
        }
        if (! known)
        {
            if (r.now < confirmedAt || r.now - confirmedAt > joinWindowNs || count == maxSides) return 0;
            bind (r);
        }
        identity = currentIdentity();
        return frames;
    }
    // What is confirmed now, without binding, joining or withdrawing anything.
    std::uint32_t peek (Word& identity) const noexcept
    {
        identity = active ? currentIdentity() : 0;
        return confirmedFrames();
    }
    Word identity() const noexcept { return active ? currentIdentity() : 0; }
    void withdraw() noexcept { *this = Book { serials }; }
    bool current() const noexcept { return active; }
    std::uint32_t confirmedFrames() const noexcept { return active ? frames : 0; }

private:
    struct Side { char project[65] {}, instance[65] {}; Word prepare {}; };
    Word serials {};
    bool active {};
    std::uint32_t frames {}, rate {}, pid {};
    std::uint8_t wrapper {}, windows {};
    char executable[128] {};
    Word confirmedAt {};
    std::array<Side, maxSides> sides {};
    std::size_t count {};

    explicit Book (Word previous) noexcept : serials (previous) {}
    Word currentIdentity() const noexcept
    { return mix (Word (pid) << 32 ^ frames, Word (rate) << 16 ^ serials) | (Word (1) << 63); }

    static bool usable (const Request& r) noexcept
    {
        return filled (r.project, sizeof (r.project)) && filled (r.instance, sizeof (r.instance))
            && filled (r.executable, sizeof (r.executable)) && r.prepare && r.now && r.pid
            && r.post <= 1 && r.windows <= 1
            && r.rate >= 8000 && r.rate <= 384000
            && eligible (r.wrapper, std::string_view (r.executable), r.windows != 0);
    }
    void bind (const Request& r) noexcept
    {
        auto& s = sides[count++];
        std::memcpy (s.project, r.project, sizeof (s.project));
        std::memcpy (s.instance, r.instance, sizeof (s.instance));
        s.prepare = r.prepare;
    }
    static constexpr Word mix (Word a, Word b) noexcept
    {
        Word x = a ^ (b + 0x9e3779b97f4a7c15ull + (a << 6) + (a >> 2));
        x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull;
        x ^= x >> 27; x *= 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }
};
}
#if defined (HYPHA_SIGNAL_EXPORT) && ! KIRIN_HYPHA_PRE_DISPLAY
extern "C" HYPHA_SIGNAL_EXPORT std::uint32_t kirin_hypha_product_confirmed_buffer_v1 (
    unsigned, const hypha::signal_product::confirmed_buffer::Request*, std::uint64_t*, std::size_t) noexcept;
#endif

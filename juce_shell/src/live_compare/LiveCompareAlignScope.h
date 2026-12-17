#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>

namespace hypha::live_compare
{
struct AlignContext
{
    std::uint64_t authority = 0, format = 0, ownerA = 0, ownerB = 0;
    bool operator== (const AlignContext& other) const noexcept
    { return authority == other.authority && format == other.format && ownerA == other.ownerA && ownerB == other.ownerB; }
    bool operator!= (const AlignContext& other) const noexcept { return ! (*this == other); }
};
struct PreAlignHost
{
    bool candidate = false;
    std::uint64_t peer = 0, conditions = 0, compensation = 0;
    bool operator== (const PreAlignHost& other) const noexcept
    {
        return candidate == other.candidate
            && (! candidate || (peer == other.peer && conditions == other.conditions && compensation == other.compensation));
    }
};
struct AlignScope
{
    AlignContext context;
    PreAlignHost host;
    bool operator== (const AlignScope& other) const noexcept
    { return context == other.context && host == other.host; }
};
#ifdef KIRIN_ALIGN_WATCH_TEST
inline void (*duringAlignScopePublicationForTest)() = nullptr;
#endif

// A lane's scope is part of its publication, not a newer side-band scope for
// an older amount. An odd tag names the sealed reservation before ownership is published. The audio thread takes one bounded observation, never spins.
class AlignScopeSlot
{
public:
    struct Peek { std::uint64_t tag = 0; bool whole = false, matching = false; };
    bool begin() noexcept
    {
        const auto last = tag.load();
        if (last >= std::numeric_limits<std::uint64_t>::max() - 1) return false;
        tag.store (last + 1);
        return true;
    }
    void prepare (std::uint64_t word, const AlignScope& scope, std::uint64_t measured) noexcept
    {
        const auto& c = scope.context;
        const auto& h = scope.host;
        const std::uint64_t fields[] { c.authority, c.format, c.ownerA, c.ownerB, h.candidate ? 1u : 0u,
                                       h.peer, h.conditions, h.compensation, measured };
        for (std::size_t i = 0; i < field.size(); ++i) field[i].store (fields[i]);
        reserved.store (word);
        sealed.store (tag.load() + 1); // fields now immutable for this exact reservation
    }
    void publish() noexcept
    {
       #ifdef KIRIN_ALIGN_WATCH_TEST
        if (duringAlignScopePublicationForTest) duringAlignScopePublicationForTest();
       #endif
        tag.fetch_add (1);
    }
    Peek peek (std::uint64_t word, const AlignScope& scope, std::uint64_t laterThan = 0) const noexcept
    {
        const auto first = tag.load();
        const auto ticket = first + (first & 1u);
        if (first == 0 || sealed.load() != ticket || reserved.load() != word) return {};
        const AlignScope sampled { { field[0].load(), field[1].load(), field[2].load(), field[3].load() },
                                   { field[4].load() != 0, field[5].load(), field[6].load(), field[7].load() } };
        const auto measured = field[8].load();
        const auto last = tag.load();
        if (last != first && last != ticket) return {};
        return { ticket, last == ticket, sampled == scope && (laterThan == 0 || measured < laterThan) };
    }
private:
    std::atomic<std::uint64_t> tag { 0 }, sealed { 0 }, reserved { 0 };
    std::array<std::atomic<std::uint64_t>, 9> field {};
};
}

#pragma once
#include <atomic>
#include <cstdint>
#include <ostream>

namespace hypha::chain_trace
{
enum class VersionSearch : std::uint64_t { none, first, staged };
enum class SearchState : std::uint64_t { none, requested, launched, launchFailed };
struct VersionTraceRow
{
    bool present = false, chosen = false;
    unsigned demand = 0, captureStatus = 0;
    std::uint64_t selection = 0, continuity = 0, accepted = 0, dropped = 0;
    std::uint64_t capture = 0, search = 0;
    static constexpr unsigned frameBits = 22;
    static constexpr std::uint64_t frameMask = (std::uint64_t { 1 } << frameBits) - 1;
};
struct VersionTraceProbe
{
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free
                   && std::atomic<bool>::is_always_lock_free);
    // Processor audio thread is the sole writer of these counters.
    std::uint64_t accepted = 0, dropped = 0;
    unsigned captureStatus = 0; // 0 not seen; 1 input gate closed; 2 queued; 3 queue full.
    void observe (unsigned outcome) noexcept
    {
        captureStatus = outcome;
        if (outcome == 2) ++accepted;
        else if (outcome == 3) ++dropped;
    }
    // V worker owns updates; the audio thread reads packed, coherent pairs.
    void publishCapture (std::uint64_t continuity, std::uint64_t frames) noexcept
    {
        capture.store ((continuity << VersionTraceRow::frameBits) | (frames & VersionTraceRow::frameMask),
                       std::memory_order_relaxed);
    }
    void publishSearch (VersionSearch branch, SearchState status) noexcept
    {
        if (status == SearchState::requested) ++attempt;
        search.store ((attempt << 4) | (static_cast<std::uint64_t> (branch) << 2)
                                    | static_cast<std::uint64_t> (status), std::memory_order_relaxed);
    }
    std::atomic<bool> enabled { false };
    std::atomic<std::uint64_t> capture { 0 }, search { 0 };
    std::uint64_t attempt = 0;
};

inline void writeVersionTrace (std::ostream& out, const VersionTraceRow& r)
{
    if (!r.present) return;
    out << ",\"referenceV\":{\"chosen\":" << (r.chosen ? "true" : "false") << ",\"demand\":" << r.demand
        << ",\"selection\":\"" << r.selection << "\",\"continuity\":\"" << r.continuity
        << "\",\"captureStatus\":" << r.captureStatus << ",\"accepted\":\"" << r.accepted
        << "\",\"dropped\":\"" << r.dropped << "\",\"captureContinuity\":\"" << (r.capture >> VersionTraceRow::frameBits)
        << "\",\"captureFrames\":" << (r.capture & VersionTraceRow::frameMask)
        << ",\"searchAttempt\":\"" << (r.search >> 4) << "\",\"searchBranch\":" << ((r.search >> 2) & 3u)
        << ",\"searchState\":" << (r.search & 3u) << '}';
}
}

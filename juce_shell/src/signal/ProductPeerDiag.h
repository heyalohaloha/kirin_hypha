#pragma once
#include "ProductSignalApi.h"
#include <array>
#include <atomic>

// Why a run lost a Hypha it had to keep watching. A local, opt-in diagnostic only: the rows
// go to auto-admission.tsv from the thread that already writes it. No ids, paths or track
// names. Noting is one atomic store, so it is safe from any thread.
namespace hypha::signal_product::peer_diag
{
enum Why : std::uint32_t
{
    invalidation = 1u, released = 2u, emptyIdentity = 4u, unobserved = 8u, frames = 16u,
    epoch = 32u, prepare = 64u, buffer = 128u, device = 256u, format = 512u, route = 1024u,
    topology = 2048u, identity = 4096u, request = 8192u, transfer = 16384u
};
enum class Path : std::uint8_t { none, detach, admit, lateFull, lateAlloc };

// What differs between the identity an endpoint registered and the one it has now.
inline std::uint32_t difference (const EndpointIdentity& was, const EndpointIdentity& now) noexcept
{
    const auto& a = was.host;
    const auto& b = now.host;
    if (! now.project[0] && ! now.instance[0]) return emptyIdentity;
    std::uint32_t bits {};
    if (! observed (b)) bits |= unobserved;
    if (a.frames != b.frames) bits |= frames;
    if (a.clockEpoch != b.clockEpoch) bits |= epoch;
    if (a.prepare != b.prepare) bits |= prepare;
    if (a.buffer != b.buffer) bits |= buffer;
    if (a.deviceIdentity != b.deviceIdentity) bits |= device;
    if (a.rate != b.rate || a.channels != b.channels || a.precision != b.precision
        || a.wrapper != b.wrapper || a.clockSource != b.clockSource) bits |= format;
    if (was.route != now.route) bits |= route;
    if (was.topology != now.topology) bits |= topology;
    if (std::strcmp (was.project, now.project) || std::strcmp (was.instance, now.instance)
        || was.post != now.post) bits |= identity;
    return bits;
}

struct Note
{
    bool reregister {}, post {}, paired {}, kept {}, sameProject {};
    std::uint8_t route {};
    Path path { Path::none };
    std::uint32_t why {}, framesWas {}, framesNow {};
};
inline std::uint64_t pack (const Note& n) noexcept
{
    return 1ULL | (std::uint64_t (n.reregister) << 1) | (std::uint64_t (n.post) << 2)
        | (std::uint64_t (n.paired) << 3) | (std::uint64_t (n.kept) << 4) | (std::uint64_t (n.sameProject) << 5)
        | (std::uint64_t (n.route & 3u) << 6) | (std::uint64_t (n.path) << 8) | (std::uint64_t (n.why & 0x7fffu) << 11)
        | (std::uint64_t (n.framesWas & 0x1fffu) << 26) | (std::uint64_t (n.framesNow & 0x1fffu) << 39);
}
inline Note unpack (std::uint64_t v) noexcept
{
    Note n;
    n.reregister = (v >> 1) & 1u; n.post = (v >> 2) & 1u; n.paired = (v >> 3) & 1u;
    n.kept = (v >> 4) & 1u; n.sameProject = (v >> 5) & 1u;
    n.route = static_cast<std::uint8_t> ((v >> 6) & 3u);
    n.path = static_cast<Path> ((v >> 8) & 7u);
    n.why = static_cast<std::uint32_t> ((v >> 11) & 0x7fffu);
    n.framesWas = static_cast<std::uint32_t> ((v >> 26) & 0x1fffu);
    n.framesNow = static_cast<std::uint32_t> ((v >> 39) & 0x1fffu);
    return n;
}

// The last few notes of this binary image. An older one is overwritten, never waited for.
struct Book
{
    std::array<std::atomic<std::uint64_t>, 32> cells {};
    std::atomic<std::uint32_t> next {};
    void add (const Note& n) noexcept
    { cells[next.fetch_add (1) % cells.size()].store (pack (n)); }
    template <typename Read>
    void drain (Read read)
    {
        for (auto& cell : cells)
            if (const auto v = cell.exchange (0)) read (unpack (v));
    }
};
inline Book book;
}

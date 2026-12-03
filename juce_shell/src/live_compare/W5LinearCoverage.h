#pragma once
#include "ReaperPdcMailbox.h"
#include "W5PreCoverage.h"
#include <cstring>
#include <optional>

namespace hypha::live_compare
{
struct W5LinearPreCoverage
{
    KirinW5PreCoverage accepted {};
    W5PdcStamp pdc;
    std::int64_t projectStart = 0, projectEnd = 0;
    std::uint64_t ring = 0, capture = 0, clockRevision = 0, format = 0;
};

// One writer in the normal PRE reservation; no allocation, lock or reread on POST callback.
class W5LinearCoveragePublication
{
public:
    void store (const W5LinearPreCoverage& p) noexcept
    {
        const auto& a = p.accepted;
        const auto& s = p.pdc;
        word.store ({ a.owner[0], a.owner[1], a.generation, a.first_serial, a.last_serial,
            bits<std::uint64_t> (a.start), bits<std::uint64_t> (a.end), s.chainA, s.chainB, s.generation,
            s.epoch, s.run, s.serial, s.delay, bits<std::uint64_t> (p.projectStart), bits<std::uint64_t> (p.projectEnd),
            p.ring, p.capture, p.clockRevision, p.format, s.control });
    }
    std::optional<W5LinearPreCoverage> read() const noexcept
    {
        std::array<std::uint64_t, 21> v {};
        if (!word.load (v) || !v[2] || !v[9]) return std::nullopt;
        return W5LinearPreCoverage {
            { { v[0], v[1] }, v[2], v[3], v[4], bits<std::int64_t> (v[5]), bits<std::int64_t> (v[6]) },
            { v[7], v[8], v[9], v[10], v[11], v[12], static_cast<std::uint32_t> (v[13]), v[20] },
            bits<std::int64_t> (v[14]), bits<std::int64_t> (v[15]), v[16], v[17], v[18], v[19] };
    }
private:
    template<class To, class From>
    static To bits (From from) noexcept
    {
        static_assert (sizeof (From) == sizeof (To));
        To to;
        std::memcpy (&to, &from, sizeof to);
        return to;
    }
    AtomicWords<21> word;
};
}

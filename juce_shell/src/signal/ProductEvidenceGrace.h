#pragma once
#include <cstdint>

// "Temporarily unreadable" is not "the condition broke". Playback, recording,
// offline render, bypass, input sound and format changes are all judged on the
// audio block itself and withdraw at once. What only the message thread reads
// (device buffer readback, a busy lock) may be this old under host load.
namespace hypha::signal_product
{
inline constexpr std::uint64_t unreadableGraceNs = 2000000000ULL;
// A take already sounding, and an offer that waits for its press, outlive a DAW
// window that stops for a while (auto-save, a slow disk, a dialog): the user does
// not go back to the first level check. Nothing new starts on evidence this old: a
// press and the PRE's first block still need the two seconds above, and the first
// tick after the stall re-reads the device, format and pair before anything else.
inline constexpr std::uint64_t inFlightGraceNs = 10000000000ULL;

constexpr bool evidenceExpired (std::uint64_t now, std::uint64_t at,
                                std::uint64_t grace = unreadableGraceNs) noexcept
{ return at == 0 || (now >= at && now - at >= grace); }

// A returned take may wait without publishing the successor. This is not
// an extension of the first-output gate or of the reservation lifetime.
constexpr bool successorEvidenceReady (std::uint64_t now, std::uint64_t pre, std::uint64_t post) noexcept
{
    return now >= pre && now >= post && ! evidenceExpired (now, pre) && ! evidenceExpired (now, post);
}

// Audio thread only. The run whose output this endpoint already replaced.
class InFlightRun
{
    std::uint64_t run {};
public:
    // A lease that replaced no output yet: its first test signal needs fresh evidence.
    bool sounding (std::uint64_t leased) const noexcept { return leased != 0 && leased == run; }
    static constexpr std::uint64_t grace (std::uint64_t leased) noexcept
    { return leased != 0 ? inFlightGraceNs : unreadableGraceNs; }
    void rendered (std::uint64_t leased, bool replaced) noexcept { if (replaced) run = leased; }
};

// The readiness observation restarts only after the same gap.
constexpr bool readinessRestarts (std::uint64_t now, std::uint64_t last) noexcept
{ return now < last || now - last >= unreadableGraceNs; }

// A POST that only stands beside other pairs (no buffer choice of its own) is still read
// whenever its name is read. Without this, one busy tick of it took it off the registry and
// ended the measurement of the pair next to it as "the pair changed".
constexpr bool readForGrace (bool measurable, bool named, bool busy) noexcept
{ return measurable || (named && ! busy); }

class ReadGrace
{
    std::uint64_t lastRead {}, unreadSince {};
public:
    // False: keep the current pair untouched and try again on the next tick.
    // A tick that read a broken condition (not merely busy) passes at once.
    bool passes (std::uint64_t now, bool read, bool onlyUnreadable) noexcept
    {
        if (read) { lastRead = now; unreadSince = 0; return true; }
        if (onlyUnreadable && lastRead != 0 && now >= lastRead)
        {
            // Time without a tick is not a failed read: count from the first one.
            if (unreadSince == 0) unreadSince = now;
            if (now - unreadSince < unreadableGraceNs && now - lastRead < inFlightGraceNs) return false;
        }
        lastRead = unreadSince = 0;
        return true;
    }
    enum class Turn { go, wait, drop };
    // `lent`: the tick went on under the registered name because its own was in use. What it saw goes
    // through at once, but it does not count as read: when the grace is over the endpoint is let go.
    Turn turn (std::uint64_t now, bool measurable, bool named, bool busy, bool lent) noexcept
    {
        const bool loan = lent && ! busy;
        if (! passes (now, readForGrace (measurable, named && ! loan, busy), busy || loan)) return loan ? Turn::go : Turn::wait;
        return lent && ! measurable ? Turn::drop : Turn::go;
    }
};
}

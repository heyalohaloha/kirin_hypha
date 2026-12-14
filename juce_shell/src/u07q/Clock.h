#pragma once
#include "../HostProcessClock.h"
#include <atomic>
#include <cstdint>
#include <limits>

namespace hypha::u07q
{
using Word = std::uint64_t;
static_assert (std::atomic<Word>::is_always_lock_free);

struct Format
{
    Word epoch = 0;
    std::uint32_t rate = 0, frames = 0;
    std::uint8_t wrapper = 0, channels = 0, precision = 0;
    bool valid() const noexcept
    {
        return epoch && rate >= 8000 && rate <= 384000 && frames && frames <= 4096
            && wrapper >= 1 && wrapper <= 3 && (channels == 1 || channels == 2)
            && (precision == 32 || precision == 64);
    }
    bool same (const Format& b) const noexcept
    {
        return rate == b.rate && frames == b.frames && wrapper == b.wrapper
            && channels == b.channels && precision == b.precision;
    }
};

inline bool nativeClock (const HostProcessClock& clock, const Format& f) noexcept
{
    const auto required = f.wrapper == 1 ? AuxiliaryClockSource::audioUnitRender
                        : f.wrapper == 2 ? AuxiliaryClockSource::vst3Continuous
                                         : AuxiliaryClockSource::aaxEngine;
    return f.valid() && clock.auxiliary.valid && clock.auxiliary.source == required
        && clock.auxiliary.samples >= 0
        && clock.auxiliary.samples <= std::numeric_limits<std::int64_t>::max() - f.frames;
}

// Single callback writer. No spin or retry on either thread. A torn read
// simply cannot be used for the non-RT preparation.
struct Passive
{
    std::atomic<Word> sequence { 0 }, shape { 0 }, epoch { 0 }, tick { 0 }, position { 0 };
    struct AuxReport
    {
        AuxiliaryClockSource source {};
        bool valid {}, inRange {}, missing {};
    };

    void publish (Format f, Word now, const HostProcessClock& clock) noexcept
    {
        sequence.fetch_add (1);
        epoch.store (f.epoch);
        tick.store (now);
        position.store (nativeClock (clock, f) ? static_cast<Word> (clock.auxiliary.samples) : UINT64_MAX);
        // The unused top byte travels with this same observation. It only
        // explains an invalid position; it never qualifies an alternate clock.
        const auto& aux = clock.auxiliary;
        const auto source = static_cast<Word> (aux.source);
        const auto inRange = aux.samples >= 0 && aux.samples <= std::numeric_limits<std::int64_t>::max() - f.frames;
        const Word diagnostic = (source < 64 ? source : 63) | (Word (aux.valid) << 6) | (Word (inRange) << 7);
        shape.store (! f.valid() ? 0 : f.rate | (Word (f.frames) << 20) | (Word (f.wrapper) << 36)
                                      | (Word (f.channels) << 40) | (Word (f.precision) << 48) | (diagnostic << 56));
        sequence.fetch_add (1);
    }

    bool read (Format& f, Word now, Word& render, AuxReport* report = nullptr) const noexcept
    {
        const auto before = sequence.load(), bits = shape.load(), when = tick.load();
        render = position.load();
        f = { epoch.load(), static_cast<std::uint32_t> (bits & 0xfffff),
              static_cast<std::uint32_t> ((bits >> 20) & 0xffff),
              static_cast<std::uint8_t> ((bits >> 36) & 15),
              static_cast<std::uint8_t> (bits >> 40), static_cast<std::uint8_t> (bits >> 48) };
        const bool fresh = before && !(before & 1) && sequence.load() == before && f.valid()
            && when && when <= now && now - when <= 500000000;
        if (fresh && report != nullptr)
            *report = { static_cast<AuxiliaryClockSource> ((bits >> 56) & 63),
                        (bits & (Word (1) << 62)) != 0, (bits & (Word (1) << 63)) != 0, render == UINT64_MAX };
        return fresh;
    }
};

// One process, exact selected pair and one serial chain. PRE opens a
// render interval, POST must close that same interval before the next PRE.
// A stationary transport, local counter or equal sample rates cannot do this.
struct PairedClock
{
    std::atomic<Word> opened { 0 }, closed { 0 };
    std::atomic<bool> fault { false };
    bool observe (bool post, const HostProcessClock& clock, Format f) noexcept
    {
        if (fault.load() || ! nativeClock (clock, f)) return fail();
        const auto start = static_cast<Word> (clock.auxiliary.samples);
        const auto end = start + f.frames;
        const auto a = opened.load(), b = closed.load();
        if (post)
        {
            // Publication can straddle a block. Do not mistake that first
            // unpaired POST for evidence; the next PRE begins the handshake.
            if (a == 0 && b == 0) return true;
            if (a != end || (b != 0 && b != start)) return fail();
            closed.store (end);
        }
        else
        {
            if (a != b || (a != 0 && start != a)) return fail();
            opened.store (end);
        }
        return true;
    }
    bool fail() noexcept { fault.store (true); return false; }
};
}
